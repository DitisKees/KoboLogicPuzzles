using AngleSharp.Dom;
using AngleSharp.Html.Parser;

namespace KoboLogicPuzzles.Server;

internal static class PersonalCollectionPages
{
    internal static PersonalPuzzle[] Ivan(string html, Uri archive)
    {
        var document = new HtmlParser().ParseDocument(html);
        return document.QuerySelectorAll("section > h3[id]")
            .Where(heading => heading.Id is { } id && (id.StartsWith("nurikabe-", StringComparison.Ordinal) ||
                id.StartsWith("slitherlink-", StringComparison.Ordinal)))
            .Select(heading => ReadLinks(heading.ParentElement!, archive, heading.Id!, heading.TextContent.Trim(), "Ivan Koswara")
                .FirstOrDefault())
            .OfType<PersonalPuzzle>().ToArray();
    }

    internal static async Task<PersonalPuzzle[]> SharedPuzzlePage(string html, Uri page, string source, string? exportedUrl,
        Func<Uri, Task<string?>> resolveShortLink)
    {
        var document = new HtmlParser().ParseDocument(html);
        var header = document.QuerySelector("h1")?.TextContent.Trim();
        var title = document.QuerySelector("meta[property='og:title']")?.GetAttribute("content") ??
            document.Title?.Split(" — ", StringSplitOptions.TrimEntries)[0] ?? "";
        var author = document.QuerySelector(".rp_eingestellt a, .author, [itemprop='author']")?.TextContent.Trim();
        var body = document.QuerySelector(".rp_html");
        if (source == "logic-masters-de")
        {
            title = document.QuerySelector(".rp_titel h2")?.TextContent.Trim() ?? title;
            const string credit = " was created by ";
            var introduction = body?.QuerySelector("p")?.TextContent.Trim();
            var creditStart = introduction?.IndexOf(credit, StringComparison.OrdinalIgnoreCase) ?? -1;
            if (introduction is not null && creditStart >= 0 && introduction.Length > creditStart + credit.Length &&
                introduction.EndsWith('.') &&
                introduction[(creditStart + credit.Length)..^1].Trim() is { Length: > 0 and <= 200 } credited)
                author = credited;
        }
        if (source == "puzzle-square-jp")
        {
            var suffix = title.LastIndexOf(" by ", StringComparison.Ordinal);
            if (suffix >= 0)
            {
                author = title[(suffix + 4)..].Split(" | ", StringSplitOptions.TrimEntries)[0];
                title = title[..suffix];
            }
        }
        if (string.IsNullOrWhiteSpace(title))
            title = header ?? page.AbsolutePath;
        if (string.IsNullOrWhiteSpace(author))
            throw new InvalidDataException("The puzzle author could not be read from the publisher's page.");
        if (exportedUrl is not null)
            return [FromLink(exportedUrl)];

        IParentNode? subtree = source == "logic-masters-de" ? body : document;
        var entries = subtree is null ? [] : ReadLinks(subtree, page, "", title, author).ToArray();
        if (entries.Length > 0 || source != "logic-masters-de" || body is null)
            return entries;
        foreach (var link in body.QuerySelectorAll("a[href]"))
        {
            if (!link.TextContent.Contains("puzz.link", StringComparison.OrdinalIgnoreCase) ||
                !Uri.TryCreate(link.GetAttribute("href"), UriKind.Absolute, out var shortUrl) ||
                shortUrl.Scheme != Uri.UriSchemeHttps || shortUrl.Host != "tinyurl.com" || !shortUrl.IsDefaultPort ||
                shortUrl.UserInfo.Length != 0 || shortUrl.Query.Length != 0 || shortUrl.Fragment.Length != 0)
                continue;
            if (await resolveShortLink(shortUrl) is { } target && PuzzLinkCollection.TryRead(target, out _, out _, out _, out _))
                return [FromLink(target)];
        }
        return [];

        PersonalPuzzle FromLink(string url)
        {
            if (!PuzzLinkCollection.TryRead(url, out var game, out _, out _, out _))
                throw new InvalidDataException("The supplied editor URL does not contain a supported board.");
            return new(game.ToString().ToLowerInvariant(), page.PathAndQuery, page.AbsoluteUri, title, author, PuzzleUrl: url);
        }
    }

    private static IEnumerable<PersonalPuzzle> ReadLinks(IParentNode subtree, Uri page, string anchor, string title, string author)
    {
        var sourceUrl = new UriBuilder(page) { Fragment = anchor }.Uri.AbsoluteUri;
        var seen = new HashSet<string>(StringComparer.Ordinal);
        foreach (var link in subtree.QuerySelectorAll("a[href], iframe[src]"))
        {
            var href = link.GetAttribute("href") ?? link.GetAttribute("src");
            if (!PuzzLinkCollection.TryRead(href, out var game, out _, out _, out _) || !seen.Add(href!))
                continue;
            var slug = game.ToString().ToLowerInvariant();
            var sourceId = anchor.Length > 0 ? anchor : page.PathAndQuery;
            if (seen.Count > 1)
                sourceId += FormattableString.Invariant($"#{seen.Count}");
            yield return new(slug, sourceId, sourceUrl, title, author, PuzzleUrl: href);
        }
    }
}
