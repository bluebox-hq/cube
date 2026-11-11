using Cube.Core.State;

namespace Cube.Core.Projection;

/// <summary>
/// The three top fields of the cube (ADR 0010): OBSERVE (Bluebox and Dynatrace), REPO (GitHub) and CODING
/// (coding agents). Each field lists what applies, most important first; one thing shows as it is, two or
/// more alternate between the first two colours. Pure function of its inputs.
/// </summary>
public static class FieldsProjection
{
    /// <summary>How long a finished coding session flashes green: about one poll after it finished.</summary>
    public static readonly TimeSpan DoneFlashFor = TimeSpan.FromMinutes(2);

    private static readonly Field Unavailable = new(FieldColor.Grey, LedPattern.Solid);
    private static readonly Field Calm = new(FieldColor.Blue, LedPattern.Breathe);
    private static readonly Field Dark = new(FieldColor.Off, LedPattern.Solid);

    /// <summary>What the OBSERVE field knows, computed by <see cref="CubeProjection"/> with the rules of the front LEDs.</summary>
    /// <param name="CriticalOpen">An open critical finding (Dynatrace problem or escalated investigation).</param>
    /// <param name="Investigating">Bluebox answered this poll and has an investigation open or running.</param>
    /// <param name="SourceUnavailable">The Bluebox poll failed, or the findings section is unavailable.</param>
    public sealed record Observe(bool CriticalOpen, bool Investigating, bool SourceUnavailable);

    public static LedFields Project(CubeMode mode, bool autoMergePaused, Observe observe, State.GitHub gitHub, bool gitHubFailed, Section<Agents>? agents, DateTimeOffset now)
    {
        ArgumentNullException.ThrowIfNull(observe);
        ArgumentNullException.ThrowIfNull(gitHub);

        if (mode == CubeMode.Incident)
        {
            var red = new Field(FieldColor.Red, LedPattern.Breathe);
            return new LedFields(red, red, red);
        }

        return new LedFields(ProjectObserve(observe), ProjectRepo(gitHub, gitHubFailed, autoMergePaused), ProjectCoding(agents, now));
    }

    /// <summary>Red: a critical finding nobody works on, or (with white) one open while Bluebox investigates. White spin: Bluebox investigates.</summary>
    private static Field ProjectObserve(Observe o)
    {
        var active = new List<Field>();
        if (o.CriticalOpen)
        {
            active.Add(new Field(FieldColor.Red, LedPattern.Breathe));
        }

        if (o.Investigating)
        {
            active.Add(new Field(FieldColor.White, LedPattern.Spin));
        }

        return Combine(active, o.SourceUnavailable ? Unavailable : Calm);
    }

    /// <summary>Green: ready to merge · red: failing checks or changes requested · amber: waits for review or assigned issues · white spin: checks run.</summary>
    private static Field ProjectRepo(State.GitHub gitHub, bool failed, bool paused)
    {
        if (paused)
        {
            return new Field(FieldColor.Amber, LedPattern.Solid);
        }

        if (failed)
        {
            return Unavailable;
        }

        var active = new List<Field>();
        if (gitHub.Prs.Any(p => p.Status == PullRequestStatus.Ready))
        {
            active.Add(new Field(FieldColor.Green, LedPattern.Breathe));
        }

        if (gitHub.Prs.Any(p => p.Status == PullRequestStatus.ChangesRequested))
        {
            active.Add(new Field(FieldColor.Red, LedPattern.Breathe));
        }

        if (gitHub.Prs.Any(p => p.Status == PullRequestStatus.Review) || gitHub.Issues.Count > 0)
        {
            active.Add(new Field(FieldColor.Amber, LedPattern.Breathe));
        }

        if (gitHub.Prs.Any(p => p.Status == PullRequestStatus.Running))
        {
            active.Add(new Field(FieldColor.White, LedPattern.Spin));
        }

        return Combine(active, Calm);
    }

    /// <summary>Amber pulse: a session waits for the owner · red: one failed · white spin: one works · green flash: one just finished.</summary>
    private static Field ProjectCoding(Section<Agents>? agents, DateTimeOffset now)
    {
        if (agents is null)
        {
            return Dark;
        }

        if (agents is not Section<Agents>.Available { Value: var a })
        {
            return Unavailable;
        }

        var active = new List<Field>();
        if (a.Waiting > 0)
        {
            active.Add(new Field(FieldColor.Amber, LedPattern.Pulse));
        }

        if (a.Failed > 0)
        {
            active.Add(new Field(FieldColor.Red, LedPattern.Breathe));
        }

        if (a.Working > 0)
        {
            active.Add(new Field(FieldColor.White, LedPattern.Spin));
        }

        if (a.Sessions.Any(s => s.State == AgentState.Done && now - s.Since < DoneFlashFor))
        {
            active.Add(new Field(FieldColor.Green, LedPattern.Pulse));
        }

        return Combine(active, Dark);
    }

    /// <summary>Nothing applies → <paramref name="idle"/>; one thing → it; more → the first two alternate, pulsing.</summary>
    private static Field Combine(List<Field> active, Field idle) => active.Count switch
    {
        0 => idle,
        1 => active[0],
        _ => new Field(active[0].Color, LedPattern.Pulse, active[1].Color),
    };
}
