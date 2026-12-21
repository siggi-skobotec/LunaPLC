// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cSharedMemory.hpp"
#include "luna_os/core/cLunaNamespace/cLunaNamespaceTypes.hpp"
namespace nsLunaPLC {
enum class ecDeviceCommand : uint32_t { idle=0, disable=1, enable=2, renewAddress=3, busy=255 };
enum class ecDeviceAck : uint32_t { none=0, success=1, failed=2, illegal=3 };
/** Local typed representative. Reports are manager snapshots; command memory
 * is delegated once at setup. One main-core submitter, one hardware owner.
 * Acceptance (SUCCESS) is distinct from asynchronous IP/link completion.
 */
class cSharedDevice {
public:
 cSharedDevice(cSharedMemory& m,uint32_t report,sDeviceChannel& channel) noexcept:m_(m),report_(report),channel_(channel){}
 ecSharedResult snapshot(sEthernetReport& out) noexcept {return m_.read(report_,&out,sizeof(out));}
 ecSharedResult publish(const sEthernetReport& in) noexcept {return m_.write(report_,&in,sizeof(in));}
 bool submit(uint32_t cmd) noexcept {
  if(!m_.isMain()||!cmd||cmd==255||__atomic_load_n(&channel_.command,__ATOMIC_ACQUIRE))return false;
  __atomic_store_n(&channel_.requestedCommand,cmd,__ATOMIC_RELEASE);
  __atomic_store_n(&channel_.acknowledgement,0U,__ATOMIC_RELEASE);
  __atomic_store_n(&channel_.command,cmd,__ATOMIC_RELEASE);return true;
 }
 uint32_t accept() noexcept {
  if(m_.isMain())return 0;
  auto c=__atomic_load_n(&channel_.command,__ATOMIC_ACQUIRE);
  if(c&&c!=255)__atomic_store_n(&channel_.command,255U,__ATOMIC_RELEASE);
  return c==255?0:c;
 }
 void acknowledge(ecDeviceAck ack) noexcept {
  if(m_.isMain())return;
  __atomic_store_n(&channel_.acknowledgement,uint32_t(ack),__ATOMIC_RELEASE);
  __atomic_store_n(&channel_.command,0U,__ATOMIC_RELEASE);
 }
 uint32_t result() const noexcept {return __atomic_load_n(&channel_.command,__ATOMIC_ACQUIRE)?0:__atomic_load_n(&channel_.acknowledgement,__ATOMIC_ACQUIRE);}
private:cSharedMemory& m_;uint32_t report_;sDeviceChannel& channel_;
};
template<> struct sLunaNamespaceObjectTraits<cSharedDevice> {
 static constexpr bool supported=true;
 static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept {
  static const sLunaNamespaceObjectTypeInfo type{"shared-device",nullptr};return type;
 }
};
}
