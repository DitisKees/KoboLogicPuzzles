#pragma once
#include <WebServer.h>
#include "WebSession.h"

namespace klp {
void webSettingsPage(WebServer& server);
void webSettingsApi(WebServer& server,const WebSession& session,bool save);
}
