################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../src/adc.c \
../src/clocks_and_modes.c \
../src/i2c.c \
../src/main.c 

OBJS += \
./src/adc.o \
./src/clocks_and_modes.o \
./src/i2c.o \
./src/main.o 

C_DEPS += \
./src/adc.d \
./src/clocks_and_modes.d \
./src/i2c.d \
./src/main.d 


# Each subdirectory must supply rules for building sources it contributes
src/%.o: ../src/%.c
	@echo 'Building file: $<'
	@echo 'Invoking: Standard S32DS C Compiler'
	arm-none-eabi-gcc "@src/adc.args" -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


