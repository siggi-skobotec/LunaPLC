################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
CPP_SRCS += \
../src/apps/L260009_V10/mimx8mm/C4_M4F/app.cpp 

OBJS += \
./src/apps/L260009_V10/mimx8mm/C4_M4F/app.o 

CPP_DEPS += \
./src/apps/L260009_V10/mimx8mm/C4_M4F/app.d 


# Each subdirectory must supply rules for building sources it contributes
src/apps/L260009_V10/mimx8mm/C4_M4F/%.o: ../src/apps/L260009_V10/mimx8mm/C4_M4F/%.cpp src/apps/L260009_V10/mimx8mm/C4_M4F/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C++ Compiler'
	arm-none-eabi-g++ -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu++11 -fabi-version=0 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


