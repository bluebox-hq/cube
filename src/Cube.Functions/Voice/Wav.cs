using System.Buffers.Binary;

namespace Cube.Functions.Voice;

/// <summary>
/// The one audio format of the voice endpoint (<c>contracts/voice.md</c>): RIFF/WAVE, PCM, 16 kHz, mono, 16-bit
/// little-endian, both directions. Nothing else is accepted, so nothing is ever transcoded.
/// </summary>
public static class Wav
{
    public const int SampleRate = 16000;
    public const int BytesPerSecond = SampleRate * 2;
    public const int HeaderBytes = 44;

    public enum Problem
    {
        None,
        NotWav,
        WrongFormat,
        TooShort,
        TooLong,
    }

    /// <summary>
    /// Checks a WAV from the cube and finds its samples. Chunks other than <c>fmt </c> and <c>data</c> are
    /// skipped; a <c>data</c> size larger than the body (a recorder that never patched it) is taken as "to the end".
    /// </summary>
    public static Problem Parse(ReadOnlySpan<byte> wav, TimeSpan min, TimeSpan max, out Range samples)
    {
        samples = default;
        if (wav.Length < 12 || !wav[..4].SequenceEqual("RIFF"u8) || !wav[8..12].SequenceEqual("WAVE"u8))
        {
            return Problem.NotWav;
        }

        var format = false;
        var at = 12;
        while (at + 8 <= wav.Length)
        {
            var id = wav.Slice(at, 4);
            var size = BinaryPrimitives.ReadUInt32LittleEndian(wav.Slice(at + 4, 4));
            var body = at + 8;
            var isData = id.SequenceEqual("data"u8);
            if (!isData && (ulong)size + (size & 1) > (ulong)(wav.Length - body))
            {
                return Problem.NotWav; // every chunk but the samples must fit in the body
            }

            if (id.SequenceEqual("fmt "u8))
            {
                if (size < 16)
                {
                    return Problem.NotWav;
                }

                var fmt = wav.Slice(body, 16);
                var tag = BinaryPrimitives.ReadUInt16LittleEndian(fmt);
                var channels = BinaryPrimitives.ReadUInt16LittleEndian(fmt[2..]);
                var rate = BinaryPrimitives.ReadUInt32LittleEndian(fmt[4..]);
                var bits = BinaryPrimitives.ReadUInt16LittleEndian(fmt[14..]);
                if (tag != 1 || channels != 1 || rate != SampleRate || bits != 16)
                {
                    return Problem.WrongFormat;
                }

                format = true;
            }
            else if (isData)
            {
                if (!format)
                {
                    return Problem.NotWav;
                }

                var length = (int)Math.Min(size, (uint)(wav.Length - body)) & ~1;
                var duration = TimeSpan.FromSeconds((double)length / BytesPerSecond);
                if (duration < min)
                {
                    return Problem.TooShort;
                }

                if (duration > max)
                {
                    return Problem.TooLong;
                }

                samples = new Range(body, body + length);
                return Problem.None;
            }

            at = body + (int)size + (int)(size & 1);
        }

        return Problem.NotWav;
    }

    /// <summary>A canonical 44-byte header followed by <paramref name="pcm"/> (16 kHz mono 16-bit).</summary>
    public static byte[] Write(ReadOnlySpan<byte> pcm)
    {
        var length = pcm.Length & ~1;
        var wav = new byte[HeaderBytes + length];
        var span = wav.AsSpan();
        "RIFF"u8.CopyTo(span);
        BinaryPrimitives.WriteUInt32LittleEndian(span[4..], (uint)(36 + length));
        "WAVE"u8.CopyTo(span[8..]);
        "fmt "u8.CopyTo(span[12..]);
        BinaryPrimitives.WriteUInt32LittleEndian(span[16..], 16);
        BinaryPrimitives.WriteUInt16LittleEndian(span[20..], 1);
        BinaryPrimitives.WriteUInt16LittleEndian(span[22..], 1);
        BinaryPrimitives.WriteUInt32LittleEndian(span[24..], SampleRate);
        BinaryPrimitives.WriteUInt32LittleEndian(span[28..], BytesPerSecond);
        BinaryPrimitives.WriteUInt16LittleEndian(span[32..], 2);
        BinaryPrimitives.WriteUInt16LittleEndian(span[34..], 16);
        "data"u8.CopyTo(span[36..]);
        BinaryPrimitives.WriteUInt32LittleEndian(span[40..], (uint)length);
        pcm[..length].CopyTo(span[HeaderBytes..]);
        return wav;
    }
}
