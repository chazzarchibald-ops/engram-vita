/*
 * Paf functions Engram calls. The SDK has no stubs for Paf's C++ API.
 * Each entry is: flags, library NID, function NID. NIDs are from ScePaf-RE's
 * .emd files, by way of fpsvita's (esp1esp1) shell/paf_stubs/ScePafRE.yml.
 *
 * Flags 8 marks a weak import, as in the SDK's _stub_weak libraries. On Enso,
 * *main plugins load before Paf does, so a strong import would be refused.
 */

	.arch armv7a

	.macro paf_stub symbol, library_nid, function_nid
	.align 4
	.global \symbol
	.type \symbol, %function
\symbol:
	.word 0x00000008
	.word \library_nid
	.word \function_nid
	.align 4
	.endm

	.section .vitalink.fstubs.ScePafCommon,"ax",%progbits
	paf_stub _ZN3paf6common18MainThreadCallList8RegisterEPFvPvES2_, 0x3C1965CD, 0x6735B503
	paf_stub _ZN3paf6common18MainThreadCallList10UnregisterEPFvPvES2_, 0x3C1965CD, 0x4A8115D5

	.section .vitalink.fstubs.ScePafToplevel,"ax",%progbits
	paf_stub _ZN3paf6Plugin4FindEPKc, 0x4D9A9DD0, 0x004D98CC
	paf_stub _ZN3paf9Framework8InstanceEv, 0x4D9A9DD0, 0xF72FC59E
	paf_stub _ZN3paf9Framework22GetEnvironmentInstanceEv, 0x4D9A9DD0, 0x2FB738A8
	paf_stub _ZN3paf6Plugin12CreateWidgetEPNS_2ui6WidgetEPKcRKNS_7IDParamES8_, 0x4D9A9DD0, 0x923F763A
	paf_stub _ZN3paf6Plugin10GetTextureERKNS_7IDParamE, 0x4D9A9DD0, 0x38FFFE8E

	.section .vitalink.fstubs.ScePafGraphics,"ax",%progbits
	paf_stub _ZN3paf5graph7SurfaceC1EPNS0_11SurfacePoolEii9ImageMode10ImageOrderiib, 0xA070D6A7, 0x7C8B2A63
	paf_stub _ZN3paf5graph7Surface4CopyEiPKv10ImageOrderii, 0xA070D6A7, 0xE57728C4
	paf_stub _ZN3paf5graph7Surface6AddRefEv, 0xA070D6A7, 0x29FC820B
	paf_stub _ZN3paf5graph11SurfacePool7GetPoolEi, 0xA070D6A7, 0x0AED177D
	paf_stub _ZN3paf5graph7Surface4LoadEPNS0_11SurfacePoolEPvxPNS1_10LoadOptionE, 0xA070D6A7, 0x9BF8E94C
	paf_stub _ZN3paf5graph7Surface7ReleaseEv, 0xA070D6A7, 0x9FAF51CF
	paf_stub _ZN3paf5gutil21GetDefaultSurfacePoolEv, 0xA070D6A7, 0xCDE30B64
	paf_stub _ZN3paf5graph7Surface4LoadEPNS0_11SurfacePoolENS_6common9SharedPtrINS_4FileEEEPNS1_10LoadOptionE, 0xA070D6A7, 0xB228A257
	paf_stub _ZN3paf5graph7TextObj17GetStyleAttributeENS0_18TextStyleAttributeEjRi, 0xA070D6A7, 0xFAAAC287
	paf_stub _ZN3paf5graph7TextObj17SetStyleAttributeENS0_18TextStyleAttributeEjji, 0xA070D6A7, 0x662D5B9C
	paf_stub _ZN3paf5graph7TextObj10InvalidateEv, 0xA070D6A7, 0xA4B1A0F8
	paf_stub _ZN3paf5graph7TextObj15GetStringBufferERPKwRj, 0xA070D6A7, 0x67094D42
	paf_stub _ZNK3paf5graph7TextObj14GetDrawObjTypeEv, 0xA070D6A7, 0x2467B7D7

	// Each library's stubs in its own section, whole: a section switch in the
	// middle of one (1.7 dev, 2026-12-02) put the TextObj stubs under
	// ScePafMisc, and SceShell crashed a few seconds into every boot.
	.section .vitalink.fstubs.ScePafMisc,"ax",%progbits
	paf_stub _ZN3paf9LocalFile4OpenEPKcjjPi, 0x3D643CE8, 0xB9FB9BD6

	.section .vitalink.fstubs.ScePafStdc,"ax",%progbits
	paf_stub _Znwj, 0xA7D28DAE, 0xFC5CD359
	paf_stub sce_paf_malloc, 0xA7D28DAE, 0x0886C1E3
	paf_stub sce_paf_free, 0xA7D28DAE, 0x347AFDD9
	paf_stub _ZdlPv, 0xA7D28DAE, 0x1B77082E

	.section .vitalink.fstubs.ScePafWidget,"ax",%progbits
	paf_stub _ZN3paf2ui11Environment11GetSceneNumEi, 0x073F8C68, 0x5E31C59D
	paf_stub _ZN3paf2ui11Environment11GetSceneTopEiRNS_14_list_iteratorIPNS0_6WidgetENS_9allocatorIS4_EEEE, 0x073F8C68, 0xFECBEF73
	paf_stub _ZN3paf2ui11Environment11GetSceneEndEiRNS_14_list_iteratorIPNS0_6WidgetENS_9allocatorIS4_EEEE, 0x073F8C68, 0x1F6C5AC2
	paf_stub _ZNK3paf2ui6Widget8GetChildEi, 0x073F8C68, 0xB8CA08DA
	paf_stub _ZN3paf2ui6Widget8FindAnimEi, 0x073F8C68, 0x31025E5E
	paf_stub _ZN3paf2ui6Widget14SetBehind_coreEPS1_, 0x073F8C68, 0xD6FB21CB
	paf_stub _ZN3paf2ui6Widget19SetForwardMost_coreEv, 0x073F8C68, 0x48A99A6F
	paf_stub _ZN3paf2ui6Widget7SetSizeERKNS_4math2v4EPNS_5TimerEiifPFvS7_PNS0_12AnimListenerEPvSA_SA_ESA_, 0x073F8C68, 0x046AA07D
	paf_stub _ZN3paf2ui5Plane10SetTextureERKNS_13intrusive_ptrINS_5graph7SurfaceEEEij, 0x073F8C68, 0x440A9334
	paf_stub _ZN3paf2ui6Widget6SetPosERKNS_4math2v4EPNS_5TimerEiifPFvS7_PNS0_12AnimListenerEPvSA_SA_ESA_, 0x073F8C68, 0xE29AB31F
	paf_stub _ZN3paf2ui6Widget8SetScaleERKNS_4math2v4EPNS_5TimerEiifPFvS7_PNS0_12AnimListenerEPvSA_SA_ESA_, 0x073F8C68, 0xEE467CF8
	paf_stub _ZN3paf2ui6Widget6SetRotERKNS_4math2v4EiPNS_5TimerEiifPFvS7_PNS0_12AnimListenerEPvSA_SA_ESA_, 0x073F8C68, 0xF50BF15B
	paf_stub _ZN3paf2ui6Widget8SetColorERKNS_4math2v4EPNS_5TimerEiifPFvS7_PNS0_12AnimListenerEPvSA_SA_ESA_, 0x073F8C68, 0x627CDA4E
	paf_stub _ZN3paf2ui6Widget12SetMetaAlphaEfPNS_5TimerEiifPFvS3_PNS0_12AnimListenerEPvS6_S6_ES6_, 0x073F8C68, 0x543F0959
	paf_stub _ZN3paf2ui6Widget12SetShowAlphaEfPNS_5TimerEiifPFvS3_PNS0_12AnimListenerEPvS6_S6_E, 0x073F8C68, 0x1D697704
	paf_stub _ZNK3paf2ui4Text11GetTypeNameEv, 0x073F8C68, 0x45AA2058
	paf_stub _ZN3paf2ui4Text9GetLengthERj, 0x073F8C68, 0xF7B5518D
	paf_stub _ZN3paf2ui4Text17GetStyleAttributeENS_5graph18TextStyleAttributeEjRi, 0x073F8C68, 0xA695F73D
	paf_stub _ZN3paf2ui4Text17GetStyleAttributeENS_5graph18TextStyleAttributeEjRNS_4math2v2E, 0x073F8C68, 0x5988C89B
	paf_stub _ZN3paf2ui4Text17SetStyleAttributeENS_5graph18TextStyleAttributeEjji, 0x073F8C68, 0x56739225
	paf_stub _ZN3paf2ui4Text10InvalidateEv, 0x073F8C68, 0xDC679268
	paf_stub _ZN3paf2ui4Text9SetStringERKNS_12basic_stringIwNS_11char_traitsIwEENS_9allocatorIwEEEEi, 0x073F8C68, 0x922FF349
	// Never called: where it is tells a BusyIndicator's vtable (loading.cpp).
	paf_stub _ZN3paf2ui13BusyIndicatorD1Ev, 0x073F8C68, 0x997E220E

	// engram_kernel.skprx's syscall, for music with the screen off. Weak: with
	// the kernel plugin not installed it's left unresolved, and not called
	// (see kernel_music in music.cpp). NIDs from vita-libs-gen on its exports.yml.
	.section .vitalink.fstubs.EngramKernel,"ax",%progbits
	.align 4
	.global engram_kernel_music
	.type engram_kernel_music, %function
engram_kernel_music:
	.word 0x00010008
	.word 0x5FDCDED4
	.word 0x982D1882
	.align 4
	.global engram_kernel_cover
	.type engram_kernel_cover, %function
engram_kernel_cover:
	.word 0x00010008
	.word 0x5FDCDED4
	.word 0xEF5A13BD
	.align 4
	.global engram_kernel_keys
	.type engram_kernel_keys, %function
engram_kernel_keys:
	.word 0x00010008
	.word 0x5FDCDED4
	.word 0x677E86F2
	.align 4
	.global engram_kernel_level
	.type engram_kernel_level, %function
engram_kernel_level:
	.word 0x00010008
	.word 0x5FDCDED4
	.word 0x9F9205BE
	.align 4
	.global engram_kernel_samples
	.type engram_kernel_samples, %function
engram_kernel_samples:
	.word 0x00010008
	.word 0x5FDCDED4
	.word 0x69018E7A
	.align 4

	.section .note.GNU-stack,"",%progbits
