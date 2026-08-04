################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
CPP_SRCS += \
../src/luna_os/SPS/Device/Input/cADC.cpp \
../src/luna_os/SPS/Device/Input/cI2C_TMP117.cpp 

OBJS += \
./src/luna_os/SPS/Device/Input/cADC.o \
./src/luna_os/SPS/Device/Input/cI2C_TMP117.o 

CPP_DEPS += \
./src/luna_os/SPS/Device/Input/cADC.d \
./src/luna_os/SPS/Device/Input/cI2C_TMP117.d 


# Each subdirectory must supply rules for building sources it contributes
src/luna_os/SPS/Device/Input/%.o: ../src/luna_os/SPS/Device/Input/%.cpp src/luna_os/SPS/Device/Input/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C++ Compiler'
	arm-none-eabi-g++ -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu++11 -fabi-version=0 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


