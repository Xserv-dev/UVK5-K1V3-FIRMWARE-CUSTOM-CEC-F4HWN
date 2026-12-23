/* Copyright 2023 Dual Tachyon
 * https://github.com/DualTachyon
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 *     Unless required by applicable law or agreed to in writing, software
 *     distributed under the License is distributed on an "AS IS" BASIS,
 *     WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *     See the License for the specific language governing permissions and
 *     limitations under the License.
 */

#include "driver/system.h"
#include "driver/systick.h"
#include "py32f071_ll_rcc.h"
#include "py32f071_ll_system.h"
#include "py32f071_ll_utils.h"
#include "misc.h"

void SYSTEM_DelayMs(uint32_t Delay)
{
    SYSTICK_DelayUs(Delay * 1000);
}

void SYSTEM_ConfigureClocks(void)
{
}

bool SYSTEM_SetCoreClock(uint8_t setting)
{
    if (setting == SYSTEM_CLOCK_48MHZ)
        return true;
    if (setting != SYSTEM_CLOCK_16MHZ && setting != SYSTEM_CLOCK_72MHZ)
        return false;
    const uint32_t hsiFrequency = setting == SYSTEM_CLOCK_16MHZ
                                ? 16000000u : 24000000u;

    LL_FLASH_SetLatency(LL_FLASH_LATENCY_2);
    LL_RCC_HSI_Enable();
    while (LL_RCC_HSI_IsReady() != 1u)
        ;

    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_HSISYS);
    while (LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_HSISYS)
        ;

    LL_RCC_PLL_Disable();
    while (LL_RCC_PLL_IsReady() != 0u)
        ;

    LL_RCC_SetHSIDiv(LL_RCC_HSI_DIV_1);
    MODIFY_REG(RCC->ICSCR, RCC_ICSCR_HSI_FS_Msk,
               (hsiFrequency == 16000000u ? 2u : 4u) << RCC_ICSCR_HSI_FS_Pos);
    LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
    LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_1);
    LL_SetSystemCoreClock(hsiFrequency);

    if (setting == SYSTEM_CLOCK_16MHZ)
    {
        LL_FLASH_SetLatency(LL_FLASH_LATENCY_0);
        return true;
    }

    LL_RCC_PLL_SetMainSource(LL_RCC_PLLSOURCE_HSI);
    LL_RCC_PLL_SetMulFactor(LL_RCC_PLLMUL_3);
    LL_RCC_PLL_Enable();
    while (LL_RCC_PLL_IsReady() != 1u)
        ;

    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_PLL);
    while (LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_PLL)
        ;

    LL_SetSystemCoreClock(72000000u);
    return true;
}
