// enhanced/DW/bd_net_start.cpp: bdNet's NAT traversal goes to the local DemonWare (docs/online.md).
#include "DW/bd_net_start.h"
#include "enhanced/local_demonware.h"

// 140410970: the original parameters, then
// - the NAT traversal port is the local DemonWare's discovery port: the hosts (mw3-stun.*, stun.*) resolve to
//   127.0.0.1 (enhanced/DW/bd_platform_socket.cpp), and the original's port 3074 is the game's own port there;
// - UPnP is disabled (its "disabled" flag, as bdUPnP::init reads it, 140411150): its discovery multicasts to the
//   LAN's router, which the enhanced build never contacts (BdSendTo), so it could only time out.
// If the local DemonWare couldn't start, the port stays the original's and discovery fails as it would offline.
extern "C" BdNetStartParams *BdInitNetStartParams(BdNetStartParams *params)
{
	BdInitNetStartParamsImpl(params);
	if (LocalDemonWare::Start() && LocalDemonWare::DiscoveryPort())
		params->natTravPort = LocalDemonWare::DiscoveryPort();
	params->upnpConfig.disabled = true;
	return params;
}
