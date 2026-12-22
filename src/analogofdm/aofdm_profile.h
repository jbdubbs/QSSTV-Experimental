// Power profile of the analog OFDM modes: the mean energy (variance) of each of the 3 x 64 coefficient classes (plane x frequency, uv = u*8+v,
// u vertical) of 320x240 4:2:0 pictures in the lapped transform of aofdm_image.cpp (luma minus 128). Every mode defines its power allocation
// from this table and nothing else, so no per-picture information is sent. Measured on 27 pictures
// (photos, screenshots, text cards) by tools/aofdm-profile.py. It is part of the on-air format: changing a number changes the schedule.
#pragma once
namespace aofdm {
static const float kProfile[192]={
  // Y plane, uv = u*8+v (u: vertical frequency, v: horizontal)
  259727.0f, 9894.0f, 3509.41f, 2037.6f, 1120.0f, 630.888f, 326.802f, 218.043f,
  12945.9f, 4154.66f, 1713.04f, 906.893f, 472.823f, 250.815f, 123.978f, 71.0663f,
  5218.61f, 1916.02f, 1153.39f, 721.519f, 383.475f, 209.765f, 102.014f, 55.15f,
  2657.26f, 997.901f, 708.917f, 521.051f, 309.644f, 168.954f, 79.1649f, 44.563f,
  1542.06f, 604.863f, 466.144f, 341.005f, 217.181f, 135.279f, 68.7078f, 38.2188f,
  915.948f, 371.931f, 281.916f, 197.529f, 150.79f, 87.781f, 52.4406f, 31.6777f,
  624.243f, 198.799f, 149.028f, 109.162f, 82.1468f, 57.0938f, 33.0923f, 22.2595f,
  586.741f, 125.217f, 92.5959f, 69.6168f, 48.7473f, 39.0662f, 25.0353f, 16.5051f,
  // Cb plane, uv = u*8+v (u: vertical frequency, v: horizontal)
  38086.7f, 1487.02f, 453.579f, 233.982f, 116.837f, 80.5041f, 57.1945f, 47.6247f,
  2840.16f, 378.223f, 157.321f, 80.5051f, 46.7729f, 31.4508f, 19.1199f, 16.9829f,
  929.137f, 196.047f, 119.9f, 58.6966f, 32.2104f, 19.1751f, 13.3147f, 12.0237f,
  400.673f, 85.9376f, 80.1293f, 46.7105f, 29.8896f, 17.0061f, 11.7953f, 10.0669f,
  202.375f, 43.7978f, 39.9891f, 33.0545f, 21.1472f, 14.4326f, 10.5476f, 7.15533f,
  169.195f, 29.9321f, 24.4346f, 24.8754f, 17.1088f, 11.4671f, 8.88046f, 7.65177f,
  87.08f, 19.7667f, 16.8814f, 14.1625f, 11.3733f, 9.83233f, 6.96262f, 6.40149f,
  90.5938f, 15.1159f, 12.6987f, 11.2347f, 9.30982f, 9.71843f, 8.17174f, 6.17884f,
  // Cr plane, uv = u*8+v (u: vertical frequency, v: horizontal)
  20785.0f, 1341.12f, 378.413f, 196.266f, 86.1113f, 60.3105f, 38.7013f, 31.1972f,
  1689.51f, 345.783f, 143.888f, 80.4556f, 43.5597f, 27.5654f, 17.3269f, 14.8863f,
  536.948f, 147.808f, 93.6788f, 52.0139f, 28.0653f, 19.3474f, 12.4149f, 11.0276f,
  228.542f, 75.3196f, 57.0762f, 33.6986f, 24.4352f, 16.0049f, 11.0089f, 9.02328f,
  111.481f, 38.9501f, 32.6847f, 25.9775f, 16.5771f, 12.4276f, 8.55922f, 7.29411f,
  78.3663f, 26.8925f, 21.9127f, 20.0444f, 13.4107f, 9.78672f, 7.43211f, 6.08101f,
  46.1142f, 17.5935f, 15.3158f, 13.3129f, 9.6381f, 8.01493f, 5.85626f, 5.19139f,
  43.1993f, 13.7592f, 12.423f, 9.17364f, 7.98452f, 6.83276f, 6.98911f, 5.6289f,
};
}
