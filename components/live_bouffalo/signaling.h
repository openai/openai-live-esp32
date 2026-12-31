// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>

int live_https_signal(const char *key, const char *offer, char *answer,
                      size_t capacity, size_t *length, bool (*cancelled)(void));
