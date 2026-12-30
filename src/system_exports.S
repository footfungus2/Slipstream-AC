# Forward non-factory exports, preserving all four Windows x64 argument
# registers, floating-point arguments, stack arguments and unwind metadata.
.macro forward name
    .section .rdata,"dr"
.Lname_\name:
    .asciz "\name"
    .text
    .p2align 4
    .globl sys_\name
    .seh_proc sys_\name
sys_\name:
    subq $136,%rsp
    .seh_stackalloc 136
    .seh_endprologue
    movq %rcx,32(%rsp)
    movq %rdx,40(%rsp)
    movq %r8,48(%rsp)
    movq %r9,56(%rsp)
    movups %xmm0,64(%rsp)
    movups %xmm1,80(%rsp)
    movups %xmm2,96(%rsp)
    movups %xmm3,112(%rsp)
    leaq .Lname_\name(%rip),%rcx
    callq slipSystemExport
    movups 64(%rsp),%xmm0
    movups 80(%rsp),%xmm1
    movups 96(%rsp),%xmm2
    movups 112(%rsp),%xmm3
    movq 32(%rsp),%rcx
    movq 40(%rsp),%rdx
    movq 48(%rsp),%r8
    movq 56(%rsp),%r9
    addq $136,%rsp
    jmp *%rax
    .seh_endproc
.endm
forward ApplyCompatResolutionQuirking
forward CompatString
forward CompatValue
forward DXGIDumpJournal
forward PIXBeginCapture
forward PIXEndCapture
forward PIXGetCaptureState
forward SetAppCompatStringPointer
forward UpdateHMDEmulationStatus
forward DXGID3D10CreateDevice
forward DXGID3D10CreateLayeredDevice
forward DXGID3D10GetLayeredDeviceSize
forward DXGID3D10RegisterLayers
forward DXGIDeclareAdapterRemovalSupport
forward DXGIDisableVBlankVirtualization
forward DXGIGetDebugInterface1
forward DXGIReportAdapterConfiguration
