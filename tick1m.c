/*
 * tick1m.c
 *  TIM2 による 1ms タイマ割り込み処理
 */

#include "ch32fun.h"
#include "tick1m.h"

static volatile uint32_t g_tick1m_count;

void TIM2_IRQHandler(void) __attribute__((interrupt));

void
tick1m_init(void)
{
	RCC->APB1PCENR |= RCC_APB1Periph_TIM2;

	/*
	 * 48MHz / (47 + 1) = 1MHz
	 * 1MHz / (999 + 1) = 1000Hz = 1ms
	 */
	TIM2->CTLR1 = 0;
	TIM2->PSC = 47;
	TIM2->ATRLR = 999;
	TIM2->CNT = 0;
	TIM2->INTFR = 0;
	TIM2->DMAINTENR |= TIM_UIE;
	TIM2->SWEVGR |= TIM_UG;

	g_tick1m_count = 0;
}

void
tick1m_fini(void)
{
	tick1m_stop();

	TIM2->DMAINTENR &= ~TIM_UIE;
	TIM2->INTFR = 0;
	TIM2->CNT = 0;
	TIM2->PSC = 0;
	TIM2->ATRLR = 0;

	NVIC_DisableIRQ(TIM2_IRQn);
	RCC->APB1PCENR &= ~RCC_APB1Periph_TIM2;
}

void
tick1m_start(void)
{
	g_tick1m_count = 0;
	TIM2->INTFR = 0;
	NVIC_EnableIRQ(TIM2_IRQn);
	TIM2->CTLR1 |= TIM_CEN;
}

void
tick1m_stop(void)
{
	TIM2->CTLR1 &= ~TIM_CEN;
	NVIC_DisableIRQ(TIM2_IRQn);
	TIM2->INTFR = 0;
}

uint32_t
tick1m_count(void)
{
	uint32_t count;

	__disable_irq();
	count = g_tick1m_count;
	__enable_irq();

	return count;
}

void
TIM2_IRQHandler(void)
{
	if ((TIM2->INTFR & TIM_UIF) == 0) {
		return;
	}

	TIM2->INTFR &= ~TIM_UIF;
	g_tick1m_count++;
}
