#pragma once
#include <WebServer.h>
#include "WebSession.h"

namespace klp {
void webSettingsPage(WebServer& server,const WebSession& session);
void webSettingsApi(WebServer& server,const WebSession& session,bool save);
}
