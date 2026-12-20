///----------------------------------------------------------------------------------------------------
/// Compatibility shim: the original sources use the Windows SDK capitalization (PdhMsg.h).
/// Case-sensitive filesystems (Linux, CachyOS) need this forwarding header to cross-compile.
///----------------------------------------------------------------------------------------------------
#pragma once
#include <pdhmsg.h>
