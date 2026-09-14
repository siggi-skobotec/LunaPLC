/*
 * I2C_TMP117.cpp
 *
 *  Created on: 24.06.2026
 *      Author: skoda
 */


#include "cI2C_TMP117.h"
#include "luna_os/cLuna.hpp"
#include "luna_os/cLunaSystemMassageCodes.hpp"
#include "luna_os/core/cTaskManager.hpp"

#include <zephyr/sys/byteorder.h>
#include <zephyr/drivers/i2c.h>

#include "zephyr/logging/log.h"
LOG_MODULE_REGISTER(LunaRTOS_TMP117, LOG_LEVEL_DBG); 

namespace nsLunaPLC
{
	extern cLuna *sgLuna;
}

nsLunaPLC::nsSPS::cI2C_TMP117::cI2C_TMP117(const struct device *i2c, uint8_t address, uint32_t update_cycle_ms)
	 : cvCycleCallback(ecSchedulerTaskId::tmp117),
	   i2c(i2c),
       i2c_address(address)
{
	sgLuna->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::input, this, 50, 0);
	this->update_cycle_ms_set = update_cycle_ms / 10;
}



void nsLunaPLC::nsSPS::cI2C_TMP117::onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id)
{
    int16_t raw;
    int ret;
	if(++this->update_actual_cycle >= update_cycle_ms_set)
	{
		this->update_actual_cycle = 0;
	
	    if (!device_is_ready(this->i2c))
	    {
	        this->valid = false;
	        sgLuna->handleSystemMessage(nsLunaPLC::ecSystemMessageCode::luna_sps_input_i2ctmp117_i2c_not_ready, "I2C not ready", 0, 0);
	        return;
	    }
	
	    ret = i2c_write_read(this->i2c, this->i2c_address,
	                         &this->ram_register, 1,
	                         &raw, 2);
	
	    if (ret)
		{
			this->valid = false;
			sgLuna->handleSystemMessage(nsLunaPLC::ecSystemMessageCode::luna_sps_input_i2ctmp117_tmp117_failed, "the communication with the TMP117 failed",ret , 0);
			return;
	    }
	
		raw = sys_be16_to_cpu(raw);
	    this->last_temp = static_cast<float>(raw) * 0.0078125f;
	    this->last_success_ms = sgLuna->ms();
	    this->valid = true;
	}//if
	
}
