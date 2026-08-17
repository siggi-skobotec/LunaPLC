################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
CPP_SRCS += \
../src/common/cMemArena.cpp \
../src/common/cXML.cpp \
../src/common/hash.cpp \
../src/common/tools.cpp 

OBJS += \
./src/common/cMemArena.o \
./src/common/cXML.o \
./src/common/hash.o \
./src/common/tools.o 

CPP_DEPS += \
./src/common/cMemArena.d \
./src/common/cXML.d \
./src/common/hash.d \
./src/common/tools.d 


# Each subdirectory must supply rules for building sources it contributes
src/common/%.o: ../src/common/%.cpp src/common/subdir.mk
	@echo 'Building file: $<'
	@echo 'Invoking: GNU Arm Cross C++ Compiler'
	arm-none-eabi-g++ -mcpu=cortex-m3 -mthumb -O0 -fmessage-length=0 -fsigned-char -ffunction-sections -fdata-sections -g3 -std=gnu++11 -fabi-version=0 -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -c -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


