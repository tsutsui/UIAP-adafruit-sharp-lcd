#ifndef TICK1M_H
#define TICK1M_H

#include <stdint.h>

void		tick1m_init(void);
void		tick1m_fini(void);

void		tick1m_start(void);
void		tick1m_stop(void);

uint32_t	tick1m_count(void);

#endif /* TICK1M_H */