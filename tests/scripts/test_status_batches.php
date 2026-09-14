<?php
// SPDX-License-Identifier: Apache-2.0
declare(strict_types=1);
require $argv[1] ?? (__DIR__.'/../../src/apps/L260009_V10/linux/status_batches.php');
function check(bool $condition, string $message): void {
    if (!$condition) { throw new RuntimeException($message); }
}
function frame(int $kind, int $time, int $mask = 0x7f): string {
    $payload = chr($kind);
    if ($kind === 4) {
        for ($i=0; $i<8; ++$i) { $payload .= chr(($mask & (1 << $i)) ? 0x3c : 0x20); }
    } else {
        $payload .= chr($mask);
        for ($i=0; $i<8; ++$i) { $payload .= pack('v', 100 * ($i+2)); }
    }
    $raw = 'L9B1'.pack('VC', $time & 0xffffffff, strlen($payload)).$payload;
    return $raw.strrev(hash('crc32c', $raw, true));
}
function cycle(StatusBatches $d, int $n, int $mask, float $now): array {
    $out=[];
    for ($k=1; $k<=4; ++$k) {
        $out=array_merge($out, $d->feed(frame($k, $n*1000+($k-1)*200, $mask), $now));
    }
    return $out;
}
$d = new StatusBatches();
$bytes='garbage';
for ($k=1;$k<=4;++$k) { $bytes.=frame($k,($k-1)*200); }
$out=[];
foreach (str_split($bytes) as $byte) { $out=array_merge($out,$d->feed($byte,0)); }
check(count($out)===1 && count($out[0])===7,'fragmented cycle');
check($out[0]['slot1']['temperature']===20.0,'scaling');
check($d->counters['resync_bytes']===7,'resync');
$bad=frame(1,1000); $bad[10]=chr(ord($bad[10])^1);
$d->feed($bad,1);
check($d->counters['invalid']===1,'crc');
$d->feed(frame(1,2000),2); $d->feed(frame(3,2400),2.4);
check($d->feed(frame(4,2600),2.6)===[],'missing quantity');
check(count(cycle($d,3,0x7f,3))===1,'recover next cycle');
$d->feed(frame(1,4000),4);
$d->feed(frame(2,4200),4.2); $d->feed(frame(3,4400),4.4);
check($d->feed(frame(4,5600),5.6)===[],'no cross-cycle stale status');
$d = new StatusBatches();
// Port 5 absent, reserve absent: never remap.
for($n=0;$n<=160;++$n) { cycle($d,$n,0x77,$n); }
check($d->ports===[2,3,4,5,6,7,8],'no reserve');
// Fewer than seven with reserve: never remap.
for($n=161;$n<=200;++$n) { cycle($d,$n,0xb7,$n); }
check($d->ports===[2,3,4,5,6,7,8],'six including reserve');
for($n=201;$n<=220;++$n) { cycle($d,$n,0xf7,$n); }
check($d->ports===[2,3,4,5,6,7,8],'short candidate');
for($n=221;$n<=232;++$n) { $out=cycle($d,$n,0xf7,$n); }
check($d->ports===[2,3,4,6,7,8,9],'reserve replaces only missing port');
check($out[0]['slot4']['name']==='1_4' && $out[0]['slot4']['temperature']===60.0,'names fixed and values move together');
$d->disconnect();
for($n=233;$n<=280;++$n) { cycle($d,$n,0xff,$n); }
check($d->ports===[2,3,4,6,7,8,9] && $d->counters['mapping_changes']===1,'mapping locked');
$d=new StatusBatches();
for($n=0;$n<120;++$n) { cycle($d,$n,0xf7,$n); }
check($d->ports===[2,3,4,5,6,7,8],'startup grace');
cycle($d,120,0xf7,120);
check($d->ports===[2,3,4,6,7,8,9],'startup grace completed');
// Wrap-safe M4 uptime.
$d=new StatusBatches();
for($k=1;$k<=4;++$k) { $out=$d->feed(frame($k,0xffffff00+($k-1)*200),1); }
check(count($out)===1,'timestamp wrap');
echo "status batch tests passed\n";
