using System.Security.Claims;
using System.Security.Cryptography;
using System.Text;
using System.Text.Encodings.Web;
using System.Threading.RateLimiting;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Http.Features;
using Microsoft.AspNetCore.Http.Timeouts;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.Extensions.Options;

namespace KoboLogicPuzzles.Server;

// Separate listener for trusted management traffic. Do not publish it publicly.
internal sealed class RemoteAccess
{
    internal const string Scheme = "PuzzleToken";
    internal const string Policy = "PuzzleClient";
    internal bool Enabled { get; }
    internal int ManagementPort { get; }
    private readonly Dictionary<string, byte[]> digests = new(StringComparer.Ordinal);

    internal RemoteAccess(IConfiguration configuration)
    {
        var mode = configuration["Authentication:Mode"] ?? "Lan";
        if (mode is not ("Lan" or "Token"))
            throw new InvalidOperationException("Authentication:Mode must be Lan or Token.");
        Enabled = mode == "Token";
        if (!Enabled)
        {
            if (!string.IsNullOrWhiteSpace(configuration["Authentication:TokenFile"]))
                throw new InvalidOperationException("A configured token file requires Authentication:Mode=Token.");
            return;
        }
        ManagementPort = configuration.GetValue("Authentication:ManagementPort", 8081);
        if (ManagementPort is < 1 or > 65535)
            throw new InvalidOperationException("Invalid management listener port.");
        var file = configuration["Authentication:TokenFile"];
        if (string.IsNullOrWhiteSpace(file))
            throw new InvalidOperationException("Token mode requires a token digest file.");
        try
        {
            // name:SHA256-of-64-character-hex-token, one entry per line.
            // Limit entries and reject duplicate names or digests.
            using var stream = File.OpenRead(file);
            if (stream.Length is < 1 or > 16384) throw new FormatException();
            using var reader = new StreamReader(stream);
            while (reader.ReadLine() is { } line)
            {
                if (string.IsNullOrWhiteSpace(line)) continue;
                var parts = line.Split(':');
                if (parts.Length != 2 || parts[0].Length is < 1 or > 64 ||
                    !parts[0].All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_') ||
                    !IsHex(parts[1]) || digests.Count >= 64)
                    throw new FormatException();
                var digest = Convert.FromHexString(parts[1]);
                if (digests.Values.Any(existing => CryptographicOperations.FixedTimeEquals(existing, digest)) ||
                    !digests.TryAdd(parts[0], digest))
                    throw new FormatException();
            }
            if (digests.Count == 0) throw new FormatException();
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or FormatException or ArgumentException)
        {
            // Never disclose file content or credential values.
            throw new InvalidOperationException("Token digest file is unreadable or invalid.");
        }
    }

    private static bool IsHex(string value) => value.Length == 64 && value.All(char.IsAsciiHexDigit);

    internal string? Authenticate(string token)
    {
        if (!IsHex(token)) return null;
        var digest = SHA256.HashData(Encoding.ASCII.GetBytes(token));
        string? match = null;
        foreach (var entry in digests)
            if (CryptographicOperations.FixedTimeEquals(entry.Value, digest)) match = entry.Key;
        return match;
    }

    internal static void AddServices(WebApplicationBuilder builder)
    {
        var access = new RemoteAccess(builder.Configuration);
        builder.Services.AddSingleton(access);
        if (!access.Enabled) return;
        builder.Services.AddAuthentication(Scheme).AddScheme<AuthenticationSchemeOptions, PuzzleTokenHandler>(Scheme, _ => { });
        builder.Services.AddAuthorization(options => options.AddPolicy(Policy,
            policy => policy.RequireAuthenticatedUser().AddAuthenticationSchemes(Scheme)));
        var requestsPerMinute = builder.Configuration.GetValue("Authentication:RequestsPerMinute", 180);
        var anonymousPerMinute = builder.Configuration.GetValue("Authentication:AnonymousPerMinute", 120);
        var concurrent = builder.Configuration.GetValue("Authentication:ConcurrentRequests", 4);
        var timeoutSeconds = builder.Configuration.GetValue("Authentication:TimeoutSeconds", 120);
        if (requestsPerMinute is < 1 or > 10000 || anonymousPerMinute is < 1 or > 10000 ||
            concurrent is < 1 or > 32 || timeoutSeconds is < 10 or > 600)
            throw new InvalidOperationException("Invalid remote access request limits.");
        builder.Services.AddRateLimiter(options =>
        {
            options.RejectionStatusCode = StatusCodes.Status429TooManyRequests;
            options.OnRejected = (context, _) =>
            {
                context.HttpContext.Response.Headers.RetryAfter =
                    context.Lease.TryGetMetadata(MetadataName.RetryAfter, out var retry)
                        ? Math.Max(1, (int)Math.Ceiling(retry.TotalSeconds)).ToString(System.Globalization.CultureInfo.InvariantCulture)
                        : "5";
                return ValueTask.CompletedTask;
            };
            // Only 64 anonymous peer buckets, plus at most 64 configured devices.
            // Do not trust X-Forwarded-For. All anonymous proxied clients share Caddy's peer bucket.
            var rate = PartitionedRateLimiter.Create<HttpContext, string>(context =>
            {
                var device = context.User.Identity?.IsAuthenticated == true ? context.User.Identity.Name : null;
                var peer = context.Connection.RemoteIpAddress?.GetHashCode() ?? 0;
                var key = device is null ? "peer:" + ((uint)peer % 64) : "device:" + device;
                return RateLimitPartition.GetFixedWindowLimiter(key, _ => new FixedWindowRateLimiterOptions
                {
                    PermitLimit = device is null ? anonymousPerMinute : requestsPerMinute,
                    Window = TimeSpan.FromMinutes(1), QueueLimit = 0, AutoReplenishment = true,
                });
            });
            var work = PartitionedRateLimiter.Create<HttpContext, string>(_ =>
                RateLimitPartition.GetConcurrencyLimiter("all", _ => new ConcurrencyLimiterOptions
                {
                    PermitLimit = concurrent, QueueLimit = 0,
                }));
            options.GlobalLimiter = PartitionedRateLimiter.CreateChained(rate, work);
        });
        builder.Services.AddRequestTimeouts(options => options.DefaultPolicy = new RequestTimeoutPolicy
        {
            Timeout = TimeSpan.FromSeconds(timeoutSeconds),
        });
    }

    private static long BodyLimit(HttpContext context) => context.Request.Path.Value switch
    {
        "/api/v2/progress" => 16L * 1024 * 1024,
        "/api/v2/puzzles/metadata" => 64L * 1024,
        _ => 1024L * 1024,
    };

    internal static void Configure(WebApplication app)
    {
        var access = app.Services.GetRequiredService<RemoteAccess>();
        if (!access.Enabled) return;
        app.UseRouting();
        app.Use(async (context, next) =>
        {
            var client = context.GetEndpoint()?.Metadata.GetMetadata<PuzzleClientEndpoint>() is not null;
            var management = context.Connection.LocalPort == access.ManagementPort;
            // No public static assets, dashboard, health, unknown routes, or management access.
            // Client requests must use the authenticated listener, even on the LAN.
            if (client == management)
            {
                context.Response.StatusCode = StatusCodes.Status404NotFound;
                return;
            }
            if (!management)
            {
                context.Response.Headers.CacheControl = "no-store";
                var size = context.Features.Get<IHttpMaxRequestBodySizeFeature>();
                if (size is { IsReadOnly: false })
                    size.MaxRequestBodySize = BodyLimit(context);
            }
            await next(context);
        });
        app.UseAuthentication();
        app.UseRateLimiter();
        app.UseAuthorization();
        app.Use(async (context, next) =>
        {
            // Reject known oversized bodies without parsing JSON or starting provider work.
            // Kestrel also enforces the limit for chunked bodies.
            if (context.GetEndpoint()?.Metadata.GetMetadata<PuzzleClientEndpoint>() is not null &&
                context.Request.ContentLength > BodyLimit(context))
            {
                context.Response.StatusCode = StatusCodes.Status413PayloadTooLarge;
                return;
            }
            await next(context);
        });
        app.UseRequestTimeouts();
    }
}

internal sealed class PuzzleClientEndpoint;

internal sealed class PuzzleTokenHandler(
    IOptionsMonitor<AuthenticationSchemeOptions> options, ILoggerFactory logger, UrlEncoder encoder, RemoteAccess access)
    : AuthenticationHandler<AuthenticationSchemeOptions>(options, logger, encoder)
{
    protected override Task<AuthenticateResult> HandleAuthenticateAsync()
    {
        var header = Request.Headers.Authorization;
        if (header.Count == 0) return Task.FromResult(AuthenticateResult.NoResult());
        var value = header.Count == 1 ? header[0] : null;
        if (value is null || !value.StartsWith("Bearer ", StringComparison.OrdinalIgnoreCase) ||
            access.Authenticate(value[7..]) is not { } device)
            return Task.FromResult(AuthenticateResult.Fail("Invalid puzzle credential."));
        var identity = new ClaimsIdentity(new[] { new Claim(ClaimTypes.Name, device) }, RemoteAccess.Scheme);
        return Task.FromResult(AuthenticateResult.Success(new AuthenticationTicket(new ClaimsPrincipal(identity), RemoteAccess.Scheme)));
    }

    protected override Task HandleChallengeAsync(AuthenticationProperties properties)
    {
        Response.Headers.WWWAuthenticate = "Bearer";
        Response.StatusCode = StatusCodes.Status401Unauthorized;
        return Task.CompletedTask;
    }
}
