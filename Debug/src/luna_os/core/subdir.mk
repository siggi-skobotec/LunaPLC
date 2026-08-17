################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
CPP_SRCS += \
../src/luna_os/core/cBuffer.cpp \
../src/luna_os/core/cPhysical.cpp \
../src/luna_os/core/cTaskManager.cpp 

OBJS += \
./src/luna_os/core/cBuffer.o \
./src/luna_os/core/cPhysical.o \
./src/luna_os/core/cTaskManager.o 

CPP_DEPS += \
./src/luna_os/core/cBuffer.d \
./src/luna_os/core/cPhysical.d \
./src/luna_os/core/cTaskManager.d 


# Each subdirectory must supply rules for building sources it contributes
src/luna_os/core/%.o: ../src/luna_os/core/%.cpp src/luna_os/core/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C++ Compiler'
	arm-none-eabi-g++ -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu++11 -fabi-version=0 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


