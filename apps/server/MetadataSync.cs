using System.Text.Json;
using System.Text.Json.Serialization;

namespace KoboLogicPuzzles.Server;

internal sealed record MetadataSyncRequest(Dictionary<string, string?>? Versions);
internal sealed record MetadataSyncEntry(string Status,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Fingerprint = null,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] JsonElement? Metadata = null);
