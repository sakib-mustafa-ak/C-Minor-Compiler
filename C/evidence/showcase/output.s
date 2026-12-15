	.text
	.file	"cminor"
	.p2align	4, 0x90                         # -- Begin function cm.fn.1
	.type	cm.fn.1,@function
cm.fn.1:                                # @cm.fn.1
	.cfi_startproc
# %bb.0:                                # %entry.0
	pushq	%rax
	.cfi_def_cfa_offset 16
	movl	%edi, 4(%rsp)
	cmpl	$2, 4(%rsp)
	setl	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	je	.LBB0_2
# %bb.1:                                # %if.then.1
	movl	$1, %eax
	popq	%rcx
	.cfi_def_cfa_offset 8
	retq
.LBB0_2:                                # %if.end.2
	.cfi_def_cfa_offset 16
	movl	4(%rsp), %eax
	movl	%eax, (%rsp)                    # 4-byte Spill
	movl	4(%rsp), %edi
	subl	$1, %edi
	callq	cm.fn.1
	movl	%eax, %ecx
	movl	(%rsp), %eax                    # 4-byte Reload
	imull	%ecx, %eax
	popq	%rcx
	.cfi_def_cfa_offset 8
	retq
.Lfunc_end0:
	.size	cm.fn.1, .Lfunc_end0-cm.fn.1
	.cfi_endproc
                                        # -- End function
	.p2align	4, 0x90                         # -- Begin function cm.fn.3
	.type	cm.fn.3,@function
cm.fn.3:                                # @cm.fn.3
	.cfi_startproc
# %bb.0:                                # %entry.0
	movl	%edi, -4(%rsp)
	movl	%esi, -8(%rsp)
	imull	$10, -4(%rsp), %eax
	addl	-8(%rsp), %eax
	retq
.Lfunc_end1:
	.size	cm.fn.3, .Lfunc_end1-cm.fn.3
	.cfi_endproc
                                        # -- End function
	.globl	main                            # -- Begin function main
	.p2align	4, 0x90
	.type	main,@function
main:                                   # @main
	.cfi_startproc
# %bb.0:                                # %entry.0
	subq	$56, %rsp
	.cfi_def_cfa_offset 64
	movl	$1, 52(%rsp)
	movl	52(%rsp), %eax
	movl	$4, 52(%rsp)
	addl	$4, %eax
	movl	%eax, 48(%rsp)
	movl	$1, 52(%rsp)
	movl	52(%rsp), %edi
	movl	$3, 52(%rsp)
	movl	$3, %esi
	callq	cm.fn.3
	movl	%eax, 44(%rsp)
	cmpl	$5, 48(%rsp)
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	jne	.LBB2_2
# %bb.1:                                # %logic.rhs.1
	cmpl	$13, 44(%rsp)
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	movl	%eax, 40(%rsp)
	jmp	.LBB2_3
.LBB2_2:                                # %logic.skip.2
	movl	$1, 40(%rsp)
.LBB2_3:                                # %logic.join.3
	cmpl	$0, 40(%rsp)
	je	.LBB2_5
# %bb.4:                                # %if.then.4
	movl	$1, %eax
	addq	$56, %rsp
	.cfi_def_cfa_offset 8
	retq
.LBB2_5:                                # %if.end.5
	.cfi_def_cfa_offset 64
	movl	$0, 36(%rsp)
	movl	$0, 32(%rsp)
.LBB2_6:                                # %for.cond.6
                                        # =>This Inner Loop Header: Depth=1
	cmpl	$5, 32(%rsp)
	setl	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	je	.LBB2_9
# %bb.7:                                # %for.body.7
                                        #   in Loop: Header=BB2_6 Depth=1
	cmpl	$1, 32(%rsp)
	sete	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	jne	.LBB2_10
	jmp	.LBB2_11
.LBB2_8:                                # %for.update.8
                                        #   in Loop: Header=BB2_6 Depth=1
	movl	32(%rsp), %eax
	addl	$1, %eax
	movl	%eax, 32(%rsp)
	jmp	.LBB2_6
.LBB2_9:                                # %for.end.9
	movl	$0, 28(%rsp)
	jmp	.LBB2_14
.LBB2_10:                               # %if.then.10
                                        #   in Loop: Header=BB2_6 Depth=1
	jmp	.LBB2_8
.LBB2_11:                               # %if.end.11
                                        #   in Loop: Header=BB2_6 Depth=1
	cmpl	$4, 32(%rsp)
	sete	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	je	.LBB2_13
# %bb.12:                               # %if.then.12
	jmp	.LBB2_9
.LBB2_13:                               # %if.end.13
                                        #   in Loop: Header=BB2_6 Depth=1
	movl	36(%rsp), %eax
	addl	32(%rsp), %eax
	movl	%eax, 36(%rsp)
	jmp	.LBB2_8
.LBB2_14:                               # %while.cond.14
                                        # =>This Inner Loop Header: Depth=1
	cmpl	$3, 28(%rsp)
	setl	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	je	.LBB2_16
# %bb.15:                               # %while.body.15
                                        #   in Loop: Header=BB2_14 Depth=1
	movl	28(%rsp), %eax
	addl	$1, %eax
	movl	%eax, 28(%rsp)
	cmpl	$2, 28(%rsp)
	sete	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	jne	.LBB2_17
	jmp	.LBB2_18
.LBB2_16:                               # %while.end.16
	movl	$0, 20(%rsp)
	jmp	.LBB2_20
.LBB2_17:                               # %if.then.17
                                        #   in Loop: Header=BB2_14 Depth=1
	jmp	.LBB2_14
.LBB2_18:                               # %if.end.18
                                        #   in Loop: Header=BB2_14 Depth=1
	movl	$99, 24(%rsp)
	movl	24(%rsp), %eax
	addl	$1, %eax
	movl	%eax, 24(%rsp)
	jmp	.LBB2_14
# %bb.19:                               # %logic.rhs.19
	.cfi_def_cfa_offset 8
	movl	$3, %edi
	callq	cm.fn.1
	movl	%eax, 20(%rsp)
	cmpl	$0, %eax
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	movl	%eax, 16(%rsp)
	jmp	.LBB2_21
.LBB2_20:                               # %logic.skip.20
	.cfi_def_cfa_offset 64
	movl	$0, 16(%rsp)
.LBB2_21:                               # %logic.join.21
	cmpl	$0, 16(%rsp)
	je	.LBB2_23
# %bb.22:                               # %if.then.22
	movl	$2, %eax
	addq	$56, %rsp
	.cfi_def_cfa_offset 8
	retq
.LBB2_23:                               # %if.end.23
	.cfi_def_cfa_offset 64
	movl	$1, %eax
	cmpl	$0, %eax
	jne	.LBB2_25
# %bb.24:                               # %logic.rhs.24
	movl	$5, 20(%rsp)
	movl	$5, %eax
	cmpl	$0, %eax
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	movl	%eax, 12(%rsp)
	jmp	.LBB2_26
.LBB2_25:                               # %logic.skip.25
	movl	$1, 12(%rsp)
.LBB2_26:                               # %logic.join.26
	cmpl	$0, 12(%rsp)
	sete	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	je	.LBB2_28
# %bb.27:                               # %if.then.27
	movl	$3, %eax
	addq	$56, %rsp
	.cfi_def_cfa_offset 8
	retq
.LBB2_28:                               # %if.end.28
	.cfi_def_cfa_offset 64
	cmpl	$5, 36(%rsp)
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	jne	.LBB2_30
# %bb.29:                               # %logic.rhs.29
	movl	$5, %edi
	callq	cm.fn.1
	cmpl	$120, %eax
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	movl	%eax, 8(%rsp)
	jmp	.LBB2_31
.LBB2_30:                               # %logic.skip.30
	movl	$1, 8(%rsp)
.LBB2_31:                               # %logic.join.31
	cmpl	$0, 8(%rsp)
	jne	.LBB2_33
# %bb.32:                               # %logic.rhs.32
	cmpl	$0, 20(%rsp)
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	cmpl	$0, %eax
	setne	%al
	andb	$1, %al
	movzbl	%al, %eax
	movl	%eax, 4(%rsp)
	jmp	.LBB2_34
.LBB2_33:                               # %logic.skip.33
	movl	$1, 4(%rsp)
.LBB2_34:                               # %logic.join.34
	cmpl	$0, 4(%rsp)
	je	.LBB2_36
# %bb.35:                               # %if.then.35
	movl	$4, %eax
	addq	$56, %rsp
	.cfi_def_cfa_offset 8
	retq
.LBB2_36:                               # %if.end.36
	.cfi_def_cfa_offset 64
	xorl	%eax, %eax
	addq	$56, %rsp
	.cfi_def_cfa_offset 8
	retq
.Lfunc_end2:
	.size	main, .Lfunc_end2-main
	.cfi_endproc
                                        # -- End function
	.section	".note.GNU-stack","",@progbits
