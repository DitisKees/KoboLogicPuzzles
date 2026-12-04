-- Secure DNS-host HTTPS transport shared by the puzzle API and GitHub updater.
local https = require("ssl.https")
local url = require("socket.url")

local TLS = {}

function TLS.validHost(host)
    if type(host) ~= "string" or #host > 253 or not host:find("%.") or host:match("^%d+%.%d+%.%d+%.%d+$")
        or host:find("[^A-Za-z0-9.%-]") or host:find("%.%.") or host:sub(1,1) == "." or host:sub(-1) == "." then
        return false
    end
    for label in host:gmatch("[^.]+") do
        if #label > 63 or not label:match("^[A-Za-z0-9]") or not label:match("[A-Za-z0-9]$") then return false end
    end
    return true
end

function TLS.origin(address)
    local parsed = url.parse(address)
    if not parsed or parsed.scheme ~= "https" or not TLS.validHost(parsed.host)
        or parsed.userinfo or parsed.user or parsed.password then return nil end
    local port = tonumber(parsed.port or 443)
    if not port or port % 1 ~= 0 or port < 1 or port > 65535 then return nil end
    return "https://" .. parsed.host:lower() .. (port == 443 and "" or ":" .. port), parsed.host:lower(), port
end

function TLS.certificateMatches(cert, host)
    if not cert or not TLS.validHost(host) then return false end
    local extensions = cert:extensions()
    local names = extensions and extensions["2.5.29.17"]
    local suffix = host:lower():match("^[^.]+(%..+)$")
    for _, name in ipairs(names and names.dNSName or {}) do
        if type(name) == "string" then
            local dnsName = name:lower()
            if dnsName == host:lower() or (suffix and dnsName == "*" .. suffix) then return true end
        end
    end
    return false
end

function TLS.create(address, caFile)
    local origin, expectedHost, expectedPort = TLS.origin(address)
    if not origin or type(caFile) ~= "string" or caFile == "" then return nil end
    local connectTLS = https.tcp{
        cafile = caFile,
        verify = "peer",
        protocol = "any",
        options = { "all", "no_sslv2", "no_sslv3", "no_tlsv1", "no_tlsv1_1" },
    }
    return function()
        local connection = connectTLS()
        local connect = connection.connect
        function connection:connect(host, port)
            if type(host) ~= "string" or host:lower() ~= expectedHost or tonumber(port) ~= expectedPort then
                return nil, "Unexpected TLS host or port"
            end
            local ok, err = connect(self, host, port)
            if not ok then return nil, err end
            if not self.sock or not TLS.certificateMatches(self.sock:getpeercertificate(), expectedHost) then
                self:close()
                return nil, "Certificate hostname mismatch"
            end
            return 1
        end
        return connection
    end
end

return TLS
