; The sculpt hook reads RDI and a stack-local std::string, and returns its index in EBX.
extern MakeSculptName:proc
extern DestroySculptName:proc

.code
CallSculptStub proc frame
    push rbx
    .pushreg rbx
    push rdi
    .pushreg rdi
    push rsi
    .pushreg rsi
    push r12
    .pushreg r12
    sub rsp, 0A8h
    .allocstack 0A8h
    .endprolog

    mov rsi, rcx
    mov rdi, r8
    mov r12, r9
    lea rcx, [rsp+r12]
    call MakeSculptName
    mov ebx, -1
    call rsi
    lea rcx, [rsp+r12]
    call DestroySculptName
    mov eax, ebx

    add rsp, 0A8h
    pop r12
    pop rsi
    pop rdi
    pop rbx
    ret
CallSculptStub endp
end
