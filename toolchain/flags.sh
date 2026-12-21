# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
#
# Canonical upstream Clang/LLD flags for Hexagon v81 + HVX 128B + HMX
# freestanding FastRPC skeleton shared libraries.
#
# Usage: source toolchain/flags.sh

export HEXAGON_ARCH="${HEXAGON_ARCH:-v81}"
export HEXAGON_TARGET="hexagon-unknown-elf"
export HEXAGON_CFLAGS="--target=${HEXAGON_TARGET} -mcpu=hexagon${HEXAGON_ARCH} -mhvx -mhvx-length=128B -mhmx -O3 -fPIC -ffreestanding -fno-stack-protector -fvisibility=hidden -ffunction-sections -fdata-sections"
export HEXAGON_LDFLAGS="--target=${HEXAGON_TARGET} -mcpu=hexagon${HEXAGON_ARCH} -shared -fPIC -nostdlib -fuse-ld=lld -Wl,--hash-style=sysv -Wl,-Bsymbolic -Wl,--no-rosegment -Wl,-z,max-page-size=0x1000 -Wl,-z,norelro -Wl,-z,nognustack -Wl,-z,separate-loadable-segments -Wl,--gc-sections"
