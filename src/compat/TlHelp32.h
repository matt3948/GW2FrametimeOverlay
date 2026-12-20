///----------------------------------------------------------------------------------------------------
/// Compatibility shim: the original sources use the Windows SDK capitalization (TlHelp32.h).
/// Case-sensitive filesystems (Linux, CachyOS) need this forwarding header to cross-compile.
///----------------------------------------------------------------------------------------------------
#pragma once
#include <tlhelp32.h>
