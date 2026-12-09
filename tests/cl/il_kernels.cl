// Built to SPIR-V by the Makefile for the clCreateProgramWithIL test.
kernel void add_ints(global int *a, global const int *b)
{
    size_t i = get_global_id(0);
    a[i] += b[i] + (int)get_local_size(0);
}
