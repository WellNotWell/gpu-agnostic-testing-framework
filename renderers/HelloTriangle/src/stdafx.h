#pragma once
#include "../../shared/D3D12Helpers.h"

inline D3D12_CPU_DESCRIPTOR_HANDLE DescHandle(D3D12_CPU_DESCRIPTOR_HANDLE base, int index, UINT stride) {
    D3D12_CPU_DESCRIPTOR_HANDLE h = base;
    h.ptr += static_cast<SIZE_T>(index) * stride;
    return h;
}
