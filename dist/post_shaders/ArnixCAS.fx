// SPDX-FileCopyrightText: Copyright 2026 Arnix
// SPDX-License-Identifier: GPL-3.0-or-later
// Arnix: contrast adaptive sharpening. Sharpens flat, soft areas more than edges that already
// have contrast, so outlines in cartoon-style games get crisp without the halos a plain sharpen
// leaves. Nine taps, cheap enough for integrated GPUs.

texture BackBufferTex : COLOR;
sampler BackBuffer { Texture = BackBufferTex; };

uniform float Sharpness <
    ui_type = "slider";
    ui_label = "Sharpness";
    ui_tooltip = "0 is gentle, 1 is the strongest.";
    ui_min = 0.0; ui_max = 1.0; ui_step = 0.01;
> = 0.5;

void VS_PostProcess(in uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD)
{
    uv = float2(float(id & 2), float((id & 1) << 1));
    pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

float4 PS_ArnixCAS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    float2 t = float2(BUFFER_RCP_WIDTH, BUFFER_RCP_HEIGHT);

    float3 a = tex2D(BackBuffer, uv + float2(-t.x, -t.y)).rgb;
    float3 b = tex2D(BackBuffer, uv + float2(0.0, -t.y)).rgb;
    float3 c = tex2D(BackBuffer, uv + float2(t.x, -t.y)).rgb;
    float3 d = tex2D(BackBuffer, uv + float2(-t.x, 0.0)).rgb;
    float3 e = tex2D(BackBuffer, uv).rgb;
    float3 f = tex2D(BackBuffer, uv + float2(t.x, 0.0)).rgb;
    float3 g = tex2D(BackBuffer, uv + float2(-t.x, t.y)).rgb;
    float3 h = tex2D(BackBuffer, uv + float2(0.0, t.y)).rgb;
    float3 i = tex2D(BackBuffer, uv + float2(t.x, t.y)).rgb;

    // Soft minimum and maximum over the cross, plus the corners.
    float3 mn = min(min(min(d, e), min(f, b)), h);
    float3 mn2 = min(min(min(mn, a), min(c, g)), i);
    mn += mn2;
    float3 mx = max(max(max(d, e), max(f, b)), h);
    float3 mx2 = max(max(max(mx, a), max(c, g)), i);
    mx += mx2;

    // Less sharpening where local contrast is already high.
    float3 amp = saturate(min(mn, 2.0 - mx) / max(mx, 1e-5));
    amp = sqrt(amp);
    float peak = -1.0 / lerp(8.0, 5.0, saturate(Sharpness));
    float3 w = amp * peak;

    float3 result = ((b + d + f + h) * w + e) / (1.0 + 4.0 * w);
    return float4(saturate(result), 1.0);
}

technique ArnixCAS <
    ui_label = "Arnix Sharpen (CAS)";
    ui_tooltip = "Contrast adaptive sharpening: crisp outlines without halos. Best for cartoon-style games and low internal resolutions.";
>
{
    pass
    {
        VertexShader = VS_PostProcess;
        PixelShader = PS_ArnixCAS;
    }
}
