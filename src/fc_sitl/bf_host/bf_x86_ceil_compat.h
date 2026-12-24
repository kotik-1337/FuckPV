/* SPDX-License-Identifier: GPL-3.0-or-later */
/* bf_x86_ceil_compat.h — T-178: x86-обход inline ceilf из UCRT.
 *
 * В UCRT x86 corecrt_math.h объявляет ceilf как __inline через double
 * ceil(), поэтому вызов ceilf в исходниках Betaflight порождает ссылку на
 * libm-функцию ceil (double) и валит check_symbols. Подключается через /FI
 * только к rpm_filter.c и osd_elements.c на x86 (после math.h): вызовы
 * ceilf(x) перенаправляются на детерминированный float32 bf_host_ceilf. */
#ifndef FC_SITL_BF_X86_CEIL_COMPAT_H
#define FC_SITL_BF_X86_CEIL_COMPAT_H

#include <math.h>

float bf_host_ceilf(float x);

#define ceilf(x) bf_host_ceilf(x)

#endif /* FC_SITL_BF_X86_CEIL_COMPAT_H */
