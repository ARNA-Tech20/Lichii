// SPDX-FileCopyrightText: Copyright 2026 Arnix
// SPDX-License-Identifier: GPL-3.0-or-later
// Arnix: brightness, contrast, saturation and gamma, set per game from Tools > Look & Colour.

texture BackBufferTex : COLOR;
sampler BackBuffer { Texture = BackBufferTex; };

uniform float Brightness <
    ui_type = "slider";
    ui_label = "Brightness";
    ui_min = -0.5; ui_max = 0.5; ui_step = 0.01;
> = 0.0;

uniform float Contrast <
    ui_type = "slider";
    ui_label = "Contrast";
    ui_min = 0.5; ui_max = 1.5; ui_step = 0.01;
> = 1.0;

uniform float Saturation <
    ui_type = "slider";
    ui_label = "Saturation";
    ui_min = 0.0; ui_max = 2.0; ui_step = 0.01;
> = 1.0;

uniform float Gamma <
    ui_type = "slider";
    ui_label = "Gamma";
    ui_min = 0.5; ui_max = 2.0; ui_step = 0.01;
> = 1.0;

void VS_PostProcess(in uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD)
{
    uv = float2(float(id & 2), float((id & 1) << 1));
    pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

float4 PS_ArnixColor(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    float3 rgb = tex2D(BackBuffer, uv).rgb;
    rgb = pow(max(rgb, 0.0), float3(1.0, 1.0, 1.0) / max(Gamma, 0.01));
    rgb = (rgb - 0.5) * Contrast + 0.5 + Brightness;
    float luma = dot(rgb, float3(0.2126, 0.7152, 0.0722));
    rgb = lerp(float3(luma, luma, luma), rgb, Saturation);
    return float4(saturate(rgb), 1.0);
}

technique ArnixColor <
    ui_label = "Arnix Colour";
    ui_tooltip = "Brightness, contrast, saturation and gamma.";
>
{
    pass
    {
        VertexShader = VS_PostProcess;
        PixelShader = PS_ArnixColor;
    }
}
