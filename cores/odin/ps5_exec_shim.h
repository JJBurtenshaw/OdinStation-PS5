/*
 * OdinStation - executable memory for Odin's code generation on the PS5 (tools/build-odin.sh puts this in front of
 * Odin's machine/core/host_code.cpp only, with -include).
 *
 * Odin asks mmap for read-write-execute memory at addresses near its own code (HostCode's take_near). The PS5 refuses
 * execute at map time; its executable memory comes from the platform layer's ps5_exec_allocate, which places a region
 * within +/-2 GiB of an anchor itself (ps5platform/exec.h). So here: a request at an address is refused at once, which
 * sends take_near on to its last try, a request anywhere; that one is given a region near this code, which is what
 * the near tries were for. munmap gives such a region back to the layer.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef ODINSTATION_PS5_EXEC_SHIM_H
#define ODINSTATION_PS5_EXEC_SHIM_H

#include <stddef.h>
#include <stdint.h>
#include <sys/mman.h>

#include <ps5platform/exec.h>

static inline void *odinstation_mmap(void *address, size_t bytes, int prot, int flags, int fd, off_t offset)
{
	if (!(prot & PROT_EXEC))
		return mmap(address, bytes, prot, flags, fd, offset);
	if (address)
		return MAP_FAILED;
	void *code = ps5_exec_allocate(bytes, (uintptr_t)&odinstation_mmap);
	return code ? code : MAP_FAILED;
}

static inline int odinstation_munmap(void *address, size_t bytes)
{
	if (ps5_exec_release(address) == 0)
		return 0;
	return munmap(address, bytes);
}

#define mmap odinstation_mmap
#define munmap odinstation_munmap

#endif
