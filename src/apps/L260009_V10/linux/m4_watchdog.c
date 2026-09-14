/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
#include "m4_watchdog_policy.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static uint64_t seconds(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
    return (uint64_t)t.tv_sec;
}
static void notify(const char *message) {
    const char *path=getenv("NOTIFY_SOCKET");
    if (!path || strlen(path)>=sizeof(((struct sockaddr_un *)0)->sun_path)) return;
    struct sockaddr_un addr={.sun_family=AF_UNIX};
    strcpy(addr.sun_path,path);
    if (path[0]=='@') addr.sun_path[0]=0;
    int fd=socket(AF_UNIX,SOCK_DGRAM|SOCK_CLOEXEC,0);
    if (fd<0) return;
    (void)sendto(fd,message,strlen(message),MSG_DONTWAIT,
        (struct sockaddr *)&addr,
        (socklen_t)(offsetof(struct sockaddr_un,sun_path)+strlen(path)+(path[0]=='@'?0:1)));
    close(fd);
}
static void pause_second(void) {
    struct timespec t={1,0};
    while (nanosleep(&t,&t) && errno==EINTR) {}
}
static void snapshot(const volatile uint32_t *source,
                     struct luna_supervision_mailbox *out) {
    uint32_t words[12];
    // Fatal commit can race a read: retry once, otherwise force next poll to
    // read the committed payload. Progress counters need no combined epoch.
    for (unsigned attempt=0; attempt<2; ++attempt) {
        uint32_t before=source[4];
        __sync_synchronize();
        for (unsigned i=0;i<12;++i) words[i]=source[i];
        __sync_synchronize();
        if (before==source[4]) { memcpy(out,words,sizeof(words)); return; }
    }
    memset(out,0,sizeof(*out));
}
static void save_record(const struct luna_supervision_mailbox *m, enum action a) {
    // Persistence is best effort; a stuck filesystem is covered by PID1's
    // 90-second service watchdog. Do not wait for network or journald replies.
    char line[384];
    int n=snprintf(line,sizeof(line),
        "time=%lld action=%s main=%u comm=%u fatal=%08x reason=%u code=%08x p1=%u p2=%u uptime=%u:%u\n",
        (long long)time(NULL),a==RESTART_M4?"restart-m4":"reboot-board",
        m->main_count,m->communication_count,m->fatal,m->reason,m->code,
        m->param1,m->param2,m->uptime_high,m->uptime_low);
    ssize_t written=write(STDERR_FILENO,line,(size_t)n);
    (void)written;
    // Bounded storage: latest recovery record, not an unbounded append log.
    int fd=open("/var/lib/luna-watchdog/last-recovery.txt",
                O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
    if (fd>=0) {
        written=write(fd,line,(size_t)n);
        if (written==n) (void)fsync(fd);
        close(fd);
    }
}
static bool restart_m4(void) {
    pid_t child=fork();
    if (child<0) return false;
    if (!child) {
        execl("/usr/bin/systemctl","systemctl","restart","l260009-m4.service",(char*)0);
        _exit(127);
    }
    uint64_t deadline=seconds()+70;
    while (seconds()<deadline) {
        int status;
        pid_t result=waitpid(child,&status,WNOHANG);
        if (result==child) return WIFEXITED(status) && WEXITSTATUS(status)==0;
        if (result<0 && errno!=EINTR) return false;
        notify("WATCHDOG=1\nSTATUS=Bounded M4 recovery");
        pause_second();
    }
    (void)kill(child,SIGKILL);
    return false; // Unit FailureAction reboots; never retry indefinitely.
}
int main(int argc,char **argv) {
    if (argc!=2) { fprintf(stderr,"usage: m4-watchdog PHYSICAL_MAILBOX_ADDRESS\n"); return 2; }
    char *end;
    errno=0;
    unsigned long address=strtoul(argv[1],&end,0);
    if (errno || *end || address<0x800000UL || address>0x820000UL-48 || address%4) return 2;
    long page=sysconf(_SC_PAGESIZE);
    if (page<=0) return 2;
    unsigned long base=address/(unsigned long)page*(unsigned long)page;
    size_t length=(size_t)(address-base)+48;
    int fd=open("/dev/mem",O_RDONLY|O_SYNC|O_CLOEXEC);
    if (fd<0) { perror("/dev/mem"); return 2; }
    void *map=mmap(NULL,length,PROT_READ,MAP_SHARED,fd,(off_t)base);
    close(fd);
    if (map==MAP_FAILED) { perror("mmap"); return 2; }
    const volatile uint32_t *memory=(const volatile uint32_t *)((char*)map+address-base);
    struct policy p;
    policy_start(&p,seconds(),false);
    notify("READY=1\nSTATUS=Watching M4 Main and RPMsg progress");
    for (;;) {
        struct luna_supervision_mailbox m;
        snapshot(memory,&m);
        enum action a=policy_step(&p,seconds(),&m);
        if (a!=HEALTHY) {
            save_record(&m,a);
            if (a==REBOOT_BOARD || !restart_m4()) return 1;
            policy_start(&p,seconds(),true);
        }
        notify("WATCHDOG=1");
        pause_second();
    }
}
