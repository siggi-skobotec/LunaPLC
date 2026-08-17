################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
CPP_SRCS += \
../src/luna_os/driver/zephyr/USBService.cpp \
../src/luna_os/driver/zephyr/cUart.cpp 

OBJS += \
./src/luna_os/driver/zephyr/USBService.o \
./src/luna_os/driver/zephyr/cUart.o 

CPP_DEPS += \
./src/luna_os/driver/zephyr/USBService.d \
./src/luna_os/driver/zephyr/cUart.d 


# Each subdirectory must supply rules for building sources it contributes
src/luna_os/driver/zephyr/%.o: ../src/luna_os/driver/zephyr/%.cpp src/luna_os/driver/zephyr/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C++ Compiler'
	arm-none-eabi-g++ -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu++11 -fabi-version=0 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


