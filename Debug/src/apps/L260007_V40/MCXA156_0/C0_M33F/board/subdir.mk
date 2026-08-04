################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../src/apps/L260007_V40/MCXA156_0/C0_M33F/board/board_early_init.c \
../src/apps/L260007_V40/MCXA156_0/C0_M33F/board/clock_config.c \
../src/apps/L260007_V40/MCXA156_0/C0_M33F/board/pin_mux.c 

C_DEPS += \
./src/apps/L260007_V40/MCXA156_0/C0_M33F/board/board_early_init.d \
./src/apps/L260007_V40/MCXA156_0/C0_M33F/board/clock_config.d \
./src/apps/L260007_V40/MCXA156_0/C0_M33F/board/pin_mux.d 

OBJS += \
./src/apps/L260007_V40/MCXA156_0/C0_M33F/board/board_early_init.o \
./src/apps/L260007_V40/MCXA156_0/C0_M33F/board/clock_config.o \
./src/apps/L260007_V40/MCXA156_0/C0_M33F/board/pin_mux.o 


# Each subdirectory must supply rules for building sources it contributes
src/apps/L260007_V40/MCXA156_0/C0_M33F/board/%.o: ../src/apps/L260007_V40/MCXA156_0/C0_M33F/board/%.c src/apps/L260007_V40/MCXA156_0/C0_M33F/board/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C Compiler'
	arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu11 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


