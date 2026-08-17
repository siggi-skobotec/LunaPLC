################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../src/boards/luna/L260009_V10/mcxe31b/board_early_init.c \
../src/boards/luna/L260009_V10/mcxe31b/clock_config.c \
../src/boards/luna/L260009_V10/mcxe31b/pin_mux.c 

C_DEPS += \
./src/boards/luna/L260009_V10/mcxe31b/board_early_init.d \
./src/boards/luna/L260009_V10/mcxe31b/clock_config.d \
./src/boards/luna/L260009_V10/mcxe31b/pin_mux.d 

OBJS += \
./src/boards/luna/L260009_V10/mcxe31b/board_early_init.o \
./src/boards/luna/L260009_V10/mcxe31b/clock_config.o \
./src/boards/luna/L260009_V10/mcxe31b/pin_mux.o 


# Each subdirectory must supply rules for building sources it contributes
src/boards/luna/L260009_V10/mcxe31b/%.o: ../src/boards/luna/L260009_V10/mcxe31b/%.c src/boards/luna/L260009_V10/mcxe31b/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C Compiler'
	arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu11 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


