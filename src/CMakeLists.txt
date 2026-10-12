# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors

# Each component lives in src/<component>/ with headers next to their sources.
# Includes are rooted at src/, e.g. #include "common/rational.h".

add_subdirectory(common)
add_subdirectory(cli)
