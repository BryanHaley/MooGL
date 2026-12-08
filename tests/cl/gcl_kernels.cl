// Kernels for test_gcl.c, compiled ahead of time by Apple's openclc as Xcode does.

kernel void square(global float *input, global float *output)
{
    size_t i = get_global_id(0);
    output[i] = input[i] * input[i];
}

// sqrt and fabs come out of openclc as __cl_sqrt and __cl_fabs, vload4 with
// its pointer qualifiers in Apple's order
kernel void builtins(global const float *in, global float *out, local float *tmp, global int *count)
{
    size_t i = get_global_id(0), l = get_local_id(0);
    tmp[l] = sqrt(in[i]) + fabs(-in[i]) + vload4(0, in).y;
    barrier(CLK_LOCAL_MEM_FENCE);
    out[i] = tmp[(l + 1) % get_local_size(0)];
    atomic_inc(count);
}

const sampler_t edge = CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_CLAMP_TO_EDGE | CLK_FILTER_NEAREST;

// each pixel plus its right neighbour, through a literal and a passed sampler
kernel void shift(read_only image2d_t src, write_only image2d_t dst, sampler_t s, global int *size)
{
    int2 p = (int2)(get_global_id(0), get_global_id(1));
    write_imagef(dst, p, read_imagef(src, edge, p + (int2)(1, 0)) + read_imagef(src, s, p));
    if (p.x == 0 && p.y == 0)
        size[0] = get_image_width(src) * 1000 + get_image_height(dst);
}
