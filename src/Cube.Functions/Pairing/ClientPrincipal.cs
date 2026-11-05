using System.Text;
using System.Text.Json;
using Microsoft.AspNetCore.Http;

namespace Cube.Functions.Pairing;

/// <summary>The signed-in user as App Service authentication (Easy Auth) presents it in X-MS-CLIENT-PRINCIPAL.</summary>
public sealed record ClientPrincipal(string ObjectId, string? TenantId, string? Name)
{
    public static ClientPrincipal? From(HttpRequest request)
    {
        var header = request.Headers["X-MS-CLIENT-PRINCIPAL"].ToString();
        if (string.IsNullOrEmpty(header))
        {
            return null;
        }

        return Parse(Encoding.UTF8.GetString(Convert.FromBase64String(header)));
    }

    public static ClientPrincipal? Parse(string json)
    {
        using var doc = JsonDocument.Parse(json);
        string? oid = null, tid = null, name = null;
        foreach (var claim in doc.RootElement.GetProperty("claims").EnumerateArray())
        {
            var type = claim.GetProperty("typ").GetString();
            var value = claim.GetProperty("val").GetString();
            switch (type)
            {
                case "http://schemas.microsoft.com/identity/claims/objectidentifier" or "oid": oid = value; break;
                case "http://schemas.microsoft.com/identity/claims/tenantid" or "tid": tid = value; break;
                case "name" or "preferred_username": name ??= value; break;
            }
        }

        return oid is null ? null : new ClientPrincipal(oid, tid, name);
    }
}
