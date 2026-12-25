namespace AnimationEngine.Dashboard.Shell;

/// <summary>
/// The server listens on this computer only, but any web page open in the browser could still send it requests. So it
/// answers only to its own name, which also defeats DNS rebinding, and changes things only for its own pages. A plain
/// visit from elsewhere, such as the way back from another site's sign-in, is let through.
/// </summary>
public static class LocalOnly
{
    public static void UseLocalOnly(this WebApplication app, int port)
    {
        string[] hosts = [$"localhost:{port}", $"127.0.0.1:{port}"];
        app.Use(async (context, next) =>
        {
            var request = context.Request;
            var origin = request.Headers.Origin.ToString();
            var reads = HttpMethods.IsGet(request.Method) || HttpMethods.IsHead(request.Method);
            var known = hosts.Contains(request.Host.Value, StringComparer.OrdinalIgnoreCase);
            var own = origin.Equals($"http://{request.Host.Value}", StringComparison.OrdinalIgnoreCase);
            if (!known || !(own || (origin.Length == 0 && reads)))
            {
                context.Response.StatusCode = StatusCodes.Status403Forbidden;
                await context.Response.WriteAsync("This address answers only to the dashboard's own pages.");
                return;
            }
            var headers = context.Response.Headers;
            headers.ContentSecurityPolicy = "default-src 'self'; img-src 'self' data: blob:; media-src 'self' blob:; frame-ancestors 'none'; form-action 'self'";
            headers.XContentTypeOptions = "nosniff";
            headers["Referrer-Policy"] = "no-referrer";
            await next();
        });
    }
}
