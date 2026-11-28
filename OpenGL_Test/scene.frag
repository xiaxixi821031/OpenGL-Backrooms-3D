#version 330 core
out vec4 FragColor;

in vec3 FragPos;
in vec3 Normal;
in vec2 TexCoord;
flat in int MatType;

uniform vec3 viewPos;
uniform vec3 viewFront;
uniform bool flashlightOn;
uniform float time;

#define MAX_LIGHTS 16
uniform int numLights;
uniform vec3 lightPositions[MAX_LIGHTS];
uniform int flickerIndex;

float hash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453123);
}

float noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash(i + vec2(0.0, 0.0)), hash(i + vec2(1.0, 0.0)), u.x),
        mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), u.x),
        u.y
    );
}

float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; i++) {
        v += a * noise(p);
        p *= 2.02;
        a *= 0.5;
    }
    return v;
}

// 线段距离场函数（用于在墙面上纯代码绘制涂鸦刻痕和箭头）
float sdSegment(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h);
}

// 生成墙面神秘红漆涂鸦（计数划痕与指引箭头）
float wallGraffiti(vec2 wallUV, float seed) {
    // 加上噪声抖动，让线条像用手指或刷子潦草画上去的
    vec2 jitter = vec2(noise(wallUV * 18.0) - 0.5, noise(wallUV * 18.0 + 7.3) - 0.5) * 0.025;
    vec2 p = wallUV + jitter;
    float d = 10.0;

    if (seed < 0.5) {
        // 图案A：四道竖向计数刻痕 + 一道斜划痕
        d = min(d, sdSegment(p, vec2(0.32, 0.42), vec2(0.31, 0.58)));
        d = min(d, sdSegment(p, vec2(0.38, 0.41), vec2(0.39, 0.59)));
        d = min(d, sdSegment(p, vec2(0.45, 0.42), vec2(0.44, 0.58)));
        d = min(d, sdSegment(p, vec2(0.51, 0.41), vec2(0.52, 0.59)));
        d = min(d, sdSegment(p, vec2(0.28, 0.55), vec2(0.56, 0.44)));
    } else {
        // 图案B：潦草的向右指引箭头
        d = min(d, sdSegment(p, vec2(0.28, 0.50), vec2(0.68, 0.50)));
        d = min(d, sdSegment(p, vec2(0.54, 0.60), vec2(0.68, 0.50)));
        d = min(d, sdSegment(p, vec2(0.54, 0.40), vec2(0.68, 0.50)));
    }

    return 1.0 - smoothstep(0.008, 0.022, d);
}

void main()
{
    vec3 albedo = vec3(0.75, 0.70, 0.45);
    float emission = 0.0;

    // 0: 潮湿短绒地毯
    if (MatType == 0) {
        vec2 uv = FragPos.xz * 18.0;
        float grain = hash(floor(uv * 3.0)) * 0.14;
        float weave = (sin(uv.x * 6.2831) * sin(uv.y * 6.2831)) * 0.04;
        float stain = fbm(FragPos.xz * 0.45) * 0.22;
        albedo = vec3(0.38, 0.32, 0.17) + grain + weave - stain;
    }
    // 1: 泛黄条纹墙纸 + 呼吸渗水暗斑 + 神秘红漆涂鸦
    else if (MatType == 1) {
        float stripe = sin(FragPos.x * 16.0 + FragPos.z * 16.0) * 0.045;
        float damp = fbm(vec2(FragPos.x + FragPos.z, FragPos.y) * 1.3);

        // 微恐元素：呼吸渗水暗斑（水渍边缘随时间像呼吸一样缓慢扩缩）
        float breath = sin(time * 1.8 + FragPos.x * 0.3 + FragPos.z * 0.3) * 0.06;
        float mold = smoothstep(0.52 + breath, 0.80, damp) * 0.36;
        albedo = vec3(0.76, 0.69, 0.40) + stripe - mold;

        // 呼吸斑块最深处带一点暗红渗色
        float vein = smoothstep(0.68 + breath, 0.85, damp);
        albedo = mix(albedo, vec3(0.28, 0.09, 0.08), vein * 0.65);

        // 微恐元素：部分墙面出现神秘暗红漆涂鸦（按 4 米格子哈希决定是否出现）
        vec2 cellID = floor(FragPos.xz / 4.0);
        float cellRand = hash(cellID);
        if (cellRand > 0.62) {
            float wallCoord = (abs(Normal.x) > 0.5) ? fract(FragPos.z / 4.0) : fract(FragPos.x / 4.0);
            float heightCoord = fract((FragPos.y + 1.6) / 3.6);
            float mark = wallGraffiti(vec2(wallCoord, heightCoord), fract(cellRand * 13.7));
            albedo = mix(albedo, vec3(0.38, 0.05, 0.04), mark * 0.88);
        }

        // 踢脚线
        if (FragPos.y < 0.18 || (FragPos.y > 1.58 && FragPos.y < 1.78) || (FragPos.y < -1.42 && FragPos.y > -1.62)) {
            albedo = vec3(0.20, 0.16, 0.10);
        }
    }
    // 2: 矿棉板吊顶
    else if (MatType == 2) {
        vec2 gridUV = fract(FragPos.xz * 0.5);
        float border = step(0.03, gridUV.x) * step(0.03, gridUV.y) * step(gridUV.x, 0.97) * step(gridUV.y, 0.97);
        float speckle = hash(floor(FragPos.xz * 45.0)) * 0.09;
        vec3 tileColor = vec3(0.55, 0.54, 0.48) - speckle;
        vec3 frameColor = vec3(0.25, 0.24, 0.21);
        albedo = mix(frameColor, tileColor, border);
    }
    // 3: 荧光灯管
    else if (MatType == 3) {
        float grille = step(0.15, fract(FragPos.x * 6.0)) * step(0.15, fract(FragPos.z * 6.0));
        albedo = mix(vec3(0.35, 0.38, 0.34), vec3(0.85, 0.86, 0.78), grille);
        emission = 0.85;
    }
    // 4: 倒悬桌椅 / 诡异木门 / 远端剪影
    else if (MatType == 4) {
        float wood = fbm(vec2(FragPos.y * 8.0, FragPos.x * 2.0)) * 0.06;
        albedo = vec3(0.14, 0.10, 0.07) + wood;
    }

    vec3 norm = normalize(Normal);
    vec3 lighting = vec3(0.035, 0.035, 0.025);

    for (int i = 0; i < numLights; ++i) {
        vec3 lightDir = lightPositions[i] - FragPos;
        float d = length(lightDir);
        lightDir = normalize(lightDir);

        float attenuation = 1.0 / (1.0 + 0.32 * d + 0.14 * d * d);

        float flicker = 1.0;
        vec3 lightColor = vec3(0.82, 0.84, 0.72);
        if (i == flickerIndex) {
            flicker = 0.45 + 0.55 * sin(time * 11.0) * cos(time * 5.7);
            lightColor = vec3(0.62, 0.88, 0.72);
        }

        float diff = max(dot(norm, lightDir), 0.1);
        lighting += lightColor * diff * attenuation * flicker * 1.1;
    }

    // 手电筒聚光灯
    if (flashlightOn) {
        vec3 toFrag = FragPos - viewPos;
        float distToEye = length(toFrag);
        vec3 spotDir = normalize(toFrag);
        float theta = dot(spotDir, normalize(viewFront));

        float cutOff = cos(radians(14.0));
        float outerCutOff = cos(radians(24.0));
        float epsilon = cutOff - outerCutOff;
        float intensity = clamp((theta - outerCutOff) / epsilon, 0.0, 1.0);

        float spotAtten = 1.0 / (1.0 + 0.08 * distToEye + 0.022 * distToEye * distToEye);
        float spotDiff = max(dot(norm, -spotDir), 0.15);
        vec3 spotColor = vec3(1.0, 0.96, 0.86);
        lighting += spotColor * spotDiff * intensity * spotAtten * 2.2;
    }

    vec3 result = (emission > 0.5) ? albedo : (albedo * lighting);

    // 暗锈红色浓雾
    float dist = length(viewPos - FragPos);
    float fogDensity = 0.16;
    float fogFactor = exp(-pow(dist * fogDensity, 2.0));
    fogFactor = clamp(fogFactor, 0.0, 1.0);

    float mistSwirl = fbm(FragPos.xz * 0.25 + vec2(time * 0.08, -time * 0.05)) * 0.06;
    vec3 fogColor = vec3(0.36, 0.07, 0.07) + vec3(mistSwirl, mistSwirl * 0.2, mistSwirl * 0.2);

    if (flashlightOn) {
        fogColor += vec3(0.12, 0.02, 0.02) * smoothstep(2.5, 13.0, dist);
    }
    vec3 finalColor = mix(fogColor, result, fogFactor);

    // 屏幕边缘暗角
    vec2 screenUV = gl_FragCoord.xy / vec2(1280.0, 720.0);
    vec2 centered = screenUV - 0.5;
    float vignette = smoothstep(0.88, 0.25, length(centered));
    finalColor *= mix(0.28, 1.0, vignette);

    FragColor = vec4(finalColor, 1.0);
}