using System.Net;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text;
using KoboLogicPuzzles.Server;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.Configuration;

namespace KoboLogicPuzzles.Server.Tests;

public sealed class RemoteAccessTests
{
    // Test-only credentials, never used in deployments.
    private static readonly string Token = new('a', 64);
    private static readonly string Second = new('b', 64);
    private static string Digest(string token) => Convert.ToHexString(SHA256.HashData(Encoding.ASCII.GetBytes(token)));

    [Theory]
    [InlineData("GET", "/api/v2/capabilities")]
    [InlineData("GET", "/api/v2/puzzles?game=nonogram")]
    [InlineData("GET", "/api/v2/puzzles/metadata?id=nonogram-webpbn-12")]
    [InlineData("GET", "/api/v2/puzzles/nonogram-webpbn-12?includeSolution=true")]
    [InlineData("POST", "/api/v2/offline-queue")]
    [InlineData("GET", "/api/v2/progress")]
    [InlineData("POST", "/api/v2/progress")]
    [InlineData("POST", "/api/v2/progress/read")]
    [InlineData("GET", "/api/v2/restore")]
    public async Task EveryClientRouteRequiresValidCredential(string method, string path)
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unauthorized request reached upstream."));
        var file = Path.GetTempFileName();
        try
        {
            await File.WriteAllTextAsync(file, $"kobo:{Digest(Token)}\n");
            await using var app = ApiTests.CreateApp(database, source, builder =>
            {
                builder.Configuration["Authentication:Mode"] = "Token";
                builder.Configuration["Authentication:TokenFile"] = file;
            });
            await app.StartAsync();
            using var client = app.GetTestClient();
            foreach (var header in new string?[] { null, "Basic abc", "Bearer short", "Bearer " + Second })
            {
                using var request = new HttpRequestMessage(new HttpMethod(method), path);
                if (header is not null) request.Headers.TryAddWithoutValidation("Authorization", header);
                if (method == "POST") request.Content = new StringContent("{}", Encoding.UTF8, "application/json");
                using var response = await client.SendAsync(request);
                Assert.Equal(HttpStatusCode.Unauthorized, response.StatusCode);
                Assert.Equal("Bearer", response.Headers.WwwAuthenticate.Single().Scheme);
            }
            Assert.Empty(database.Store.ReadProgressIndex());
        }
        finally { File.Delete(file); }
    }

    [Fact]
    public async Task ValidDeviceWorksButPublicManagementAndUnknownRoutesAreDenied()
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream call."));
        var file = Path.GetTempFileName();
        try
        {
            await File.WriteAllTextAsync(file, $"kobo:{Digest(Token)}\nsecond:{Digest(Second)}\n");
            await using var app = ApiTests.CreateApp(database, source, builder =>
            {
                builder.Configuration["Authentication:Mode"] = "Token";
                builder.Configuration["Authentication:TokenFile"] = file;
            });
            await app.StartAsync();
            using var client = app.GetTestClient();
            foreach (var token in new[] { Token, Second })
            {
                client.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", token);
                using var valid = await client.GetAsync("/api/v2/capabilities");
                Assert.Equal(HttpStatusCode.OK, valid.StatusCode);
                using var restore = await client.GetAsync("/api/v2/restore");
                Assert.Equal(HttpStatusCode.OK, restore.StatusCode);
            }
            foreach (var path in new[] { "/", "/index.html", "/dashboard", "/api/v2/dashboard", "/api/v2/hashi/status",
                         "/api/v2/puzzle-team/status", "/health", "/api/v2/future" })
            {
                using var denied = await client.GetAsync(path);
                Assert.Equal(HttpStatusCode.NotFound, denied.StatusCode);
            }
            using var wrongMethod = await client.PostAsync("/api/v2/capabilities", new StringContent("{}"));
            Assert.Equal(HttpStatusCode.NotFound, wrongMethod.StatusCode);
            var privateHealth = await app.GetTestServer().SendAsync(context =>
            {
                context.Connection.LocalPort = 8081;
                context.Request.Path = "/health";
                context.Request.Method = "GET";
            });
            Assert.Equal(200, privateHealth.Response.StatusCode);
            var privateClient = await app.GetTestServer().SendAsync(context =>
            {
                context.Connection.LocalPort = 8081;
                context.Request.Path = "/api/v2/capabilities";
                context.Request.Method = "GET";
            });
            Assert.Equal(404, privateClient.Response.StatusCode);
        }
        finally { File.Delete(file); }
    }

    [Fact]
    public void ConfigurationFailsClosedAndRevocationTakesEffectOnReload()
    {
        var file = Path.GetTempFileName();
        try
        {
            var configuration = new ConfigurationManager();
            configuration["Authentication:Mode"] = "Token";
            Assert.Throws<InvalidOperationException>(() => new RemoteAccess(configuration));
            configuration["Authentication:TokenFile"] = file;
            foreach (var invalid in new[] { "", "wrong", $"kobo:{Digest(Token)}\nkobo:{Digest(Second)}",
                         $"kobo:{Digest(Token)}\nsecond:{Digest(Token)}" })
            {
                File.WriteAllText(file, invalid);
                Assert.Throws<InvalidOperationException>(() => new RemoteAccess(configuration));
            }
            File.WriteAllText(file, $"kobo:{Digest(Token)}\nsecond:{Digest(Second)}");
            var access = new RemoteAccess(configuration);
            Assert.Equal("kobo", access.Authenticate(Token));
            Assert.Equal("second", access.Authenticate(Second));
            File.WriteAllText(file, $"second:{Digest(Second)}");
            var reloaded = new RemoteAccess(configuration);
            Assert.Null(reloaded.Authenticate(Token));
            Assert.Equal("second", reloaded.Authenticate(Second));
            Assert.Null(reloaded.Authenticate("invalid"));
            configuration["Authentication:Mode"] = "Typo";
            Assert.Throws<InvalidOperationException>(() => new RemoteAccess(configuration));
        }
        finally { File.Delete(file); }
    }

    [Fact]
    public async Task DeviceRateLimitReturnsRetryAfter()
    {
        using var database = new TestDatabase();
        using var source = TestData.Source(_ => throw new InvalidOperationException("Unexpected upstream call."));
        var file = Path.GetTempFileName();
        try
        {
            await File.WriteAllTextAsync(file, $"kobo:{Digest(Token)}");
            await using var app = ApiTests.CreateApp(database, source, builder =>
            {
                builder.Configuration["Authentication:Mode"] = "Token";
                builder.Configuration["Authentication:TokenFile"] = file;
                builder.Configuration["Authentication:RequestsPerMinute"] = "1";
            });
            await app.StartAsync();
            using var client = app.GetTestClient();
            client.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", Token);
            using var first = await client.GetAsync("/api/v2/progress");
            Assert.Equal(HttpStatusCode.OK, first.StatusCode);
            using var second = await client.GetAsync("/api/v2/progress");
            Assert.Equal(HttpStatusCode.TooManyRequests, second.StatusCode);
            Assert.NotNull(second.Headers.RetryAfter);
        }
        finally { File.Delete(file); }
    }
}
