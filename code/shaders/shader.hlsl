struct PSInput
{
    float4 position : SV_POSITION;
    float3 color : COLOR;
};

cbuffer cb0 : register(b0)
{
    row_major float4x4 mvp;
}

// Vertex Shader
PSInput VSMain(unsigned int index : SV_VertexID)
{
    PSInput result;

    static float3 positions[3] =
    {
        float3(-0.43f, -0.25f, 0.0f),
        float3(0.0f, 0.5f, 0.0f),
        float3(0.43f, -0.25f, 0.0f)
    };

    static float3 colors[3] =
    {
        float3(1.0f, 0.0f, 0.0f),
        float3(0.0, 1.0f, 0.0f),
        float3(0.0f, 0.0f, 1.0f)
    };

    float2 inputPos = positions[index];

    result.position = mul(float4(positions[index], 1.0f), mvp);
    result.color = colors[index];

    return result;
}

// Pixel Shader
float4 PSMain(PSInput input) : SV_TARGET
{
    return float4(input.color.r, input.color.g, input.color.b, 1.0);
}
