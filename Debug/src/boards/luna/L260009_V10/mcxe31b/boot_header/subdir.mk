################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../src/boards/luna/L260009_V10/mcxe31b/boot_header/boot_header.c 

C_DEPS += \
./src/boards/luna/L260009_V10/mcxe31b/boot_header/boot_header.d 

OBJS += \
./src/boards/luna/L260009_V10/mcxe31b/boot_header/boot_header.o 


# Each subdirectory must supply rules for building sources it contributes
src/boards/luna/L260009_V10/mcxe31b/boot_header/%.o: ../src/boards/luna/L260009_V10/mcxe31b/boot_header/%.c src/boards/luna/L260009_V10/mcxe31b/boot_header/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C Compiler'
	arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu11 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


