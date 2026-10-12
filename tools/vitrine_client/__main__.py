# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
import sys

from vitrine_client import smoke

sys.exit(smoke(sys.argv[1]))
