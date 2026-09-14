/*
 * cI2C_TMP117.h
 *
 *  Created on: 24.06.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_SPS_DEVICE_INPUT_CI2C_TMP117_H_
#define LUNA_OS_SPS_DEVICE_INPUT_CI2C_TMP117_H_

#include "luna_os/core/cTaskManager.hpp"

namespace nsLunaPLC
{
	namespace nsSPS
	{
		class cI2C_TMP117 : public cvCycleCallback
		{
		private:
			const struct device *i2c;
			
			uint8_t				 i2c_address;
			
			uint8_t				 ram_register = 0x00;
			
			uint32_t			 update_cycle_ms_set;
			uint32_t			 update_actual_cycle = 0;
			
			float				 last_temp = 0;
			uint64_t last_success_ms = 0;
			bool valid = false;
			
		public:
			cI2C_TMP117(const struct device *i2c, uint8_t address, uint32_t update_cycle_ms);
			
			void 	onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) override;
			
			float 	get_temp() {return this->last_temp;}
			bool hasFreshValue(uint64_t now_ms) const
			{ return valid && now_ms - last_success_ms < 1500; }
		};
	}
}


#endif /* LUNA_OS_SPS_DEVICE_INPUT_CI2C_TMP117_H_ */
