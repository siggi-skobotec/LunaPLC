################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
CPP_SRCS += \
../src/luna_os/core/DeSAB/cPackage.cpp 

OBJS += \
./src/luna_os/core/DeSAB/cPackage.o 

CPP_DEPS += \
./src/luna_os/core/DeSAB/cPackage.d 


# Each subdirectory must supply rules for building sources it contributes
src/luna_os/core/DeSAB/%.o: ../src/luna_os/core/DeSAB/%.cpp src/luna_os/core/DeSAB/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C++ Compiler'
	arm-none-eabi-g++ -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu++11 -fabi-version=0 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


