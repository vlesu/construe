// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_net/agent.h"
#include "api_net/server.h"

namespace construe::api::net {

using Json = construe::Json;

using api_net::MAX_CLIENTS;
using api_net::MAX_MESSAGE_BYTES;
using api_net::UI_BLOCK_LIMIT_MS;

using Outgoing = api_net::Outgoing;
using DocumentEntry = api_net::DocumentEntry;
using ClientInfo = api_net::ClientInfo;
using Host = api_net::Host;
using Server = api_net::Server;

}
