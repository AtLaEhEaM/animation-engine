using System.ComponentModel;

namespace AnimationEngine.Dashboard.Production;

/// <summary>The pages that make videos: Videos, New video, Library and Settings. All they know comes from the video service.</summary>
public static class ProductionExtensions
{
    public static void AddProduction(this IServiceCollection services) => services.AddSingleton<VideoService>();

    public static void MapProduction(this WebApplication app)
    {
        app.MapMethods("/api/studio/{**path}", ["GET", "HEAD", "POST", "PATCH"], (HttpContext context, VideoService service) =>
        {
            context.Request.Path.StartsWithSegments("/api/studio", out var path);
            return service.ForwardAsync(context, path);
        });
        app.MapPost("/api/service/start", (VideoService service) =>
        {
            try
            {
                service.Start();
                return Results.NoContent();
            }
            catch (Win32Exception)
            {
                return Results.Json(new { message = "The video service could not be started. Start it yourself: python -m orchestrator serve" }, statusCode: 500);
            }
        });
    }
}
