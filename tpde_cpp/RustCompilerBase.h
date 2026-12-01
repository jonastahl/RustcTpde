#pragma once
#include <optional>

#include "RustAdaptor.h"
#include "RustCompiler.h"
#include "deps/tpde/tpde/include/tpde/CompilerBase.hpp"

namespace tpde_rust {
  enum class LibFunc {
    divti3,
    udivti3,
    modti3,
    umodti3,
    fmod,
    fmodf,
    fmodf16,
    floorf,
    floor,
    ceilf,
    ceil,
    roundf,
    round,
    nearbyintf,
    nearbyint,
    rintf,
    rint,
    lround,
    lroundf,
    memcpy,
    memset,
    memmove,
    memcmp,
    resume,
    powisf2,
    powidf2,
    trunc,
    truncf,
    fma,
    fmaf,
    pow,
    powf,
    sin,
    sinf,
    cos,
    cosf,
    tan,
    tanf,
    asin,
    asinf,
    acos,
    acosf,
    atan,
    atanf,
    atan2,
    atan2f,
    sinh,
    sinhf,
    cosh,
    coshf,
    tanh,
    tanhf,
    log,
    logf,
    logl,
    logf128,
    log2,
    log2f,
    log10,
    log10f,
    exp,
    expf,
    exp2,
    exp2f,
    modf,
    modff,
    frexp,
    frexpf,
    trunctfsf2,
    trunctfdf2,
    extendsftf2,
    extenddftf2,
    eqtf2,
    netf2,
    gttf2,
    getf2,
    lttf2,
    letf2,
    unordtf2,
    floatsitf,
    floatditf,
    floatunditf,
    floatunsitf,
    floattisf,
    floattidf,
    floatuntisf,
    floatuntidf,
    fixtfdi,
    fixunstfdi,
    fixsfti,
    fixdfti,
    fixunssfti,
    fixunsdfti,
    addtf3,
    subtf3,
    multf3,
    divtf3,
    MAX
  };

  template<typename Adaptor, typename Derived, typename Config>
  struct RustCompilerBase : RustCompiler, tpde::CompilerBase<Adaptor, Derived, Config> {
    using Base = tpde::CompilerBase<Adaptor, Derived, Config>;

    using IRValueRef = Base::IRValueRef;
    using IRBlockRef = Base::IRBlockRef;
    using IRFuncRef = Base::IRFuncRef;
    using ScratchReg = Base::ScratchReg;
    using ValuePartRef = Base::ValuePartRef;
    using ValuePart = Base::ValuePart;
    using ValueRef = Base::ValueRef;
    using GenericValuePart = Base::GenericValuePart;
    using InstRange = Base::InstRange;

    using SecRef = tpde::SecRef;
    using SymRef = tpde::SymRef;

    using AsmReg = Base::AsmReg;

    std::vector<SymRef> global_symbols;
    std::vector<SymRef> ir_func_syms;

    using ValInfo = Adaptor::ValInfo;

    struct ValRefSpecial {
      enum MODE : uint8_t {
        CONST = 4,
      };

      uint8_t mode;
      IRValueRef data;

    private:
      ValRefSpecial(uint8_t mode, IRValueRef ref) : mode(mode), data{ref} {
      }

    public:
      static ValRefSpecial make_const(IRValueRef data) {
        return {CONST, data};
      }
    };

    tpde::util::BumpAllocator<> const_allocator;

    explicit RustCompilerBase(RustAdaptor *adaptor) : Base{adaptor} {
      static_assert(tpde::Compiler<Derived, Config>);
      static_assert(std::is_same_v<Adaptor, RustAdaptor>);
    }

    Derived *derived() { return static_cast<Derived *>(this); }

    const Derived *derived() const { return static_cast<Derived *>(this); }

    bool compile_to_elf(ModuleTpde &mod, std::vector<uint8_t> &buf) override;

    void reset() override {
      const_allocator.reset();
      global_symbols.clear();
      libfunc_syms.fill({});
      Base::reset();
    }

    [[nodiscard]] std::span<const u32> cur_succs() const {
      return this->adaptor->block_succs(this->analyzer.block_ref(this->cur_block_idx));
    }

    static bool cur_func_may_emit_calls() { return true; }

    SymRef cur_personality_func() const;

    static bool try_force_fixed_assignment(IRValueRef) { return false; }

    void setup_var_ref_assignments() {
    }

    RustAdaptor::ValueParts val_parts(IRValueRef val) const {
      return this->adaptor->val_parts(val);
    }

    std::optional<ValRefSpecial> val_ref_special(IRValueRef value) {
      if (value.is_const() || value.is_const_vector()
          || value.is_any_global() || value.is_func()) {
        return ValRefSpecial::make_const(value);
      }
      return std::nullopt;
    }

    ValuePart const_vector_part(const ConstVector &vec, u32 part) {
      const Type part_ty = vector_parts(vec.ty).second;
      const u32 data_bytes = size_of_type(part_ty) / 8;
      const u8 *src = vec.data.data() + size_t{part} * data_bytes;
      if (data_bytes == 16) {
        u64 *data = new (const_allocator) u64[2];
        std::memcpy(data, src, 16);
        return ValuePart(data, 16, tpde::RegBank{1});
      }
      u64 word = 0;
      std::memcpy(&word, src, data_bytes);
      return ValuePart(word, part_size_bytes(part_ty), reg_bank_of_type(part_ty));
    }

    ValuePart val_part_ref_special(const ValRefSpecial &vrs, u32 part) {
      if (vrs.data.is_const_vector()) {
        return const_vector_part(this->adaptor->get_const_vectors()[vrs.data.content()], part);
      }
      if (vrs.data.is_const()) {
        const Const imm = this->adaptor->const_value(vrs.data);

        if (imm.ty == Type::i128) {
          assert(part == 0 || part == 1);
          return ValuePart(part == 1 ? imm.data1 : imm.data2, 8, tpde::RegBank{0});
        }

        auto size = size_of_type(imm.ty) / 8;
        auto reg_bank = reg_bank_of_type(imm.ty);

        if (!is_vector(imm.ty)) {
          return ValuePart(imm.data2, size, reg_bank);
        }

        if (size >= 16) {
          u64 *data = new (const_allocator) u64[2];
          data[0] = imm.data2;
          data[1] = imm.data1;
          return ValuePart(data, 16, reg_bank);
        }
        if (size == 8) {
          return ValuePart(imm.data2, 8, reg_bank);
        }

        // small vectors with less than 64 bits occupy the low bits of one XMM part
        return ValuePart(imm.data2 & ((u64{1} << (size * 8)) - 1), part_size_bytes(imm.ty), reg_bank);
      } {
        u32 loc_id = this->adaptor->starts_index[vrs.data.marker()] + vrs.data.global_content();
        if (vrs.data.is_global_ptr()) {
          loc_id += this->adaptor->globals_count;
        }
        tpde::ValLocalIdx local_idx{loc_id};

        auto *assignment = this->val_assignment(local_idx);
        if (!assignment) {
          this->init_variable_ref(local_idx, loc_id - this->adaptor->starts_index[IR::MARKER_GLOBAL >> 29]);
          assignment = this->val_assignment(local_idx);
        }
        return ValuePart{local_idx, assignment, 0, /*owned=*/false};
      }
    }

    void prologue_assign_arg(tpde::CCAssigner *cc_assigner,
                             u32 arg_idx,
                             IRValueRef arg) {
      const Type ty = Base::adaptor->type_of_ref(arg);
      // Vectors need to have an alignment of at least 16 bytes
      u32 align = is_vector(ty) ? std::max(size_of_type(ty) / 8, 16u) : size_of_type(ty) / 8;
      bool allow_split = derived()->arg_allow_split_reg_stack_passing(IR::Operand(arg_idx));
      Base::prologue_assign_arg(cc_assigner, arg_idx, arg, align, allow_split);
    }

    void define_func_idx(IRFuncRef func, const u32 idx) {
      ir_func_syms[func - this->adaptor->get_functions().data()] = this->func_syms[idx];
    }

    struct IntBinaryOp {
    private:
      static constexpr u32 index_mask = (1 << 4) - 1;
      static constexpr u32 bit_symm = 1 << 4;
      static constexpr u32 bit_signed = 1 << 5;
      static constexpr u32 bit_ext_lhs = 1 << 6;
      static constexpr u32 bit_ext_rhs = 1 << 7;
      static constexpr u32 bit_div = 1 << 8;
      static constexpr u32 bit_rem = 1 << 9;
      static constexpr u32 bit_shift = 1 << 10;

    public:
      enum Value : u32 {
        add = 0 | bit_symm,
        sub = 1,
        mul = 2 | bit_symm,
        udiv = 3 | bit_ext_lhs | bit_ext_rhs | bit_div,
        sdiv = 4 | bit_signed | bit_ext_lhs | bit_ext_rhs | bit_div,
        urem = 5 | bit_ext_lhs | bit_ext_rhs | bit_rem,
        srem = 6 | bit_signed | bit_ext_lhs | bit_ext_rhs | bit_rem,
        land = 7 | bit_symm,
        lor = 8 | bit_symm,
        lxor = 9 | bit_symm,
        shl = 10 | bit_shift,
        shr = 11 | bit_ext_lhs | bit_shift,
        ashr = 12 | bit_signed | bit_ext_lhs | bit_shift,
        num_ops = 13
      };

      Value op;

      constexpr IntBinaryOp(Value op) : op(op) {
      }

      /// Whether the operation is symmetric.
      constexpr bool is_symmetric() const { return op & bit_symm; }
      /// Whether the operation is signed and therefore needs sign-extension.
      constexpr bool is_signed() const { return op & bit_signed; }
      /// Whether the operation needs the first operand extended.
      constexpr bool needs_lhs_ext() const { return op & bit_ext_lhs; }
      /// Whether the operation needs the second operand extended.
      constexpr bool needs_rhs_ext() const { return op & bit_ext_rhs; }
      /// Whether the operation is a div
      constexpr bool is_div() const { return op & bit_div; }
      /// Whether the operation is a rem
      constexpr bool is_rem() const { return op & bit_rem; }
      /// Whether the operation is a shift
      constexpr bool is_shift() const { return op & bit_shift; }

      constexpr unsigned index() const { return op & index_mask; }

      bool operator==(const IntBinaryOp &o) const { return op == o.op; }
    };

    std::array<SymRef, static_cast<size_t>(LibFunc::MAX)> libfunc_syms;

    bool compile(ModuleTpde &mod);

    bool compile_inst(RustAdaptor::IRInstRef, InstRange);

    bool compile_unknown(RustAdaptor::IRInstRef inst, const ValInfo &, u64) {
      const IR::Instr instr = this->adaptor->get_instruction(inst);
      assert(false);
      return false;
    }

    bool compile_int_binary_op(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_int_binary_op_i128(RustAdaptor::IRInstRef, const ValInfo &, IntBinaryOp);

    bool compile_float_binary_op(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_overflowable(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_overflow(IR::Instr, IR::Instr);

    bool compile_saturating_intrin(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_ret(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_br(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_switch(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_select(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_unreachable(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_gep(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_store(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_store_generic(IR::Instr, GenericValuePart &&);
    bool compile_store_atomic(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_load(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_copy(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_load_generic(IR::Instr, GenericValuePart &&);
    bool compile_load_atomic(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_memcpy(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_memmove(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_memset(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_memcmp(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_call(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_invoke(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_landing_pad(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_resume(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_cast(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_int_ext(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_int_trunc(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_float_ext_trunc(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_float_to_int(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_int_to_float(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_neg(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_fneg(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_not(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_fcmp(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_ctpop(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_bswap(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_ct_lz_tz(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_rotate(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_tls_addr(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_funnel_shift(RustAdaptor::IRInstRef, const ValInfo &, u64);

    static bool is_const_vec(IRValueRef vec);
    u64 const_vector_elem(IRValueRef vec, unsigned idx);
    void extract_element(ValueRef &vec_vr, unsigned idx, Type ty, ValuePart &out);
    void insert_element(ValueRef &vec_vr, unsigned idx, Type ty, GenericValuePart &&el);
    bool compile_extract_element(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_insert_element(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_shuffle_vector(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_icmp_vector(IR::Instr);
    bool compile_fmuladd(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_vector_reduce(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_vector_splat(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_vector_conv(IR::Instr);
    bool compile_select_bitmask(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_vector_bitmask(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_masked_mem(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_fabs(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_fsqrt(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_fminmax(RustAdaptor::IRInstRef, const ValInfo &, u64);

    void encode_load_elem(GenericValuePart &&addr, Type ty, ValuePart &out);
    void encode_store_elem(GenericValuePart &&addr, Type ty, GenericValuePart &&val);
    GenericValuePart elem_stack_addr(ValueRef &vec_vr, unsigned idx, u32 elem_sz);

    using SelectFnTy = bool (Derived::*)(GenericValuePart &&, GenericValuePart &&,
                                         GenericValuePart &&, ValuePart &);
    static SelectFnTy select_fn(Type ty) {
      switch (ty) {
        case Type::i64:
        case Type::ptr: return &Derived::encode_select_i64;
        case Type::f32: return &Derived::encode_select_f32;
        case Type::f64: return &Derived::encode_select_f64;
        default: return &Derived::encode_select_i32;
      }
    }

    // Element-wise fallback for vector operations without encode function (like
    // TPDE-LLVM): fn(idx, out, elems...) computes element idx of result from
    // element idx of each vector operand.
    template<typename Fn, typename... Ops>
    void map_elements(IRValueRef result, Fn &&fn, Ops... ops) {
      constexpr size_t N = sizeof...(Ops);
      const auto [nelem, res_elem] = vector_info(this->adaptor->type_of_ref(result));
      const std::array<Type, N> elem_tys{vector_info(this->adaptor->type_of_ref(ops)).second...};
      std::array<ValueRef, N> vrs{this->val_ref(ops)...};
      ValueRef res = this->result_ref(result);
      for (u32 i = 0; i != nelem; ++i) {
        std::array<ValuePartRef, N> elems{ValuePartRef{this, reg_bank_of_type(vector_info(this->adaptor->type_of_ref(ops)).second)}...};
        for (size_t j = 0; j != N; ++j) {
          ValueRef unowned = vrs[j].disowned();
          derived()->extract_element(unowned, i, elem_tys[j], elems[j]);
        }
        ValuePartRef out{this, reg_bank_of_type(res_elem)};
        std::apply([&](auto &...e) { fn(i, out, std::move(e)...); }, elems);
        derived()->insert_element(res, i, res_elem, std::move(out));
      }
    }

    bool compile_abort(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_cmpxchg(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_atomicrmw(RustAdaptor::IRInstRef, const ValInfo &, u64);
    bool compile_fence(RustAdaptor::IRInstRef, const ValInfo &, u64);

    bool compile_copysign(RustAdaptor::IRInstRef, const ValInfo &, u64);

    SymRef get_libfunc_sym(LibFunc func);

    bool hook_post_func_sym_init();
  };

  #define DEFINE_U64_ENUM(Name, ...) \
    struct Name { \
        enum Value : u64 { __VA_ARGS__ }; \
        Value v = static_cast<Value>(0); \
        constexpr Name() = default; \
        constexpr Name(Value val) : v(val) {} \
        constexpr operator Value() const { return v; } \
    };

  DEFINE_U64_ENUM(FloatBinaryOp, add, sub, mul, div, rem)
  DEFINE_U64_ENUM(FloatCmpOp, OEQ, OGT, OGE, OLT, OLE, ONE, ORD, UNO, UEQ, UGT, UGE, ULT, ULE, UNE)
  DEFINE_U64_ENUM(OverflowOp, uadd, sadd, usub, ssub, umul, smul)
  DEFINE_U64_ENUM(ReduceOp, add, mul, land, lor, lxor, smin, umin, fmin, smax, umax, fmax, any, all)
  constexpr u64 REDUCE_ORDERED = 1 << 8;
  DEFINE_U64_ENUM(MaskedMemOp, gather, scatter, load, store)

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_to_elf(
    ModuleTpde &mod, std::vector<uint8_t> &buf) {
    if (!compile(mod)) {
      return false;
    }

    buf = this->assembler.build_object_file();
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  RustCompilerBase<Adaptor, Derived, Config>::SymRef
  RustCompilerBase<Adaptor, Derived, Config>::cur_personality_func() const {
    const Function *func = this->adaptor->cur_func;
    if (!func->has_personality) {
      return {};
    }
    return this->ir_func_syms[func->personality];
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile(ModuleTpde &mod) {
    if (!this->adaptor->switch_module(mod)) {
      return false;
    }

    this->ir_func_syms.assign(this->adaptor->get_functions().size(), {});

    if (!Base::compile()) {
      return false;
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_inst(RustAdaptor::IRInstRef inst_ref, InstRange) {
    TPDE_LOG_TRACE("Compiling inst {}", this->adaptor->inst_fmt_ref(inst_ref));
    static constexpr auto fns = []() constexpr {
      using CompileFn =
          bool (Derived::*)(RustAdaptor::IRInstRef, const ValInfo &, u64);
      std::array<std::pair<CompileFn, u64>, static_cast<size_t>(InstructionKind::Last)> res{};
      res.fill({&Derived::compile_unknown, 0});

      auto set_fn = [&](InstructionKind kind, CompileFn fn, u64 val = 0) {
        res[static_cast<std::size_t>(kind)] = {fn, val};
      };

      // Int math
      set_fn(InstructionKind::Add, &Derived::compile_overflowable, IntBinaryOp::add);
      set_fn(InstructionKind::Sub, &Derived::compile_overflowable, IntBinaryOp::sub);
      set_fn(InstructionKind::Mul, &Derived::compile_overflowable, IntBinaryOp::mul);
      set_fn(InstructionKind::uDiv, &Derived::compile_int_binary_op, IntBinaryOp::udiv);
      set_fn(InstructionKind::sDiv, &Derived::compile_int_binary_op, IntBinaryOp::sdiv);
      set_fn(InstructionKind::uRem, &Derived::compile_int_binary_op, IntBinaryOp::urem);
      set_fn(InstructionKind::sRem, &Derived::compile_int_binary_op, IntBinaryOp::srem);
      set_fn(InstructionKind::Neg, &Derived::compile_neg);

      // Float math
      set_fn(InstructionKind::fAdd, &Derived::compile_float_binary_op, FloatBinaryOp::add);
      set_fn(InstructionKind::fSub, &Derived::compile_float_binary_op, FloatBinaryOp::sub);
      set_fn(InstructionKind::fMul, &Derived::compile_float_binary_op, FloatBinaryOp::mul);
      set_fn(InstructionKind::fDiv, &Derived::compile_float_binary_op, FloatBinaryOp::div);
      set_fn(InstructionKind::fRem, &Derived::compile_float_binary_op, FloatBinaryOp::rem);
      set_fn(InstructionKind::fNeg, &Derived::compile_fneg);

      // Logic
      set_fn(InstructionKind::And, &Derived::compile_int_binary_op, IntBinaryOp::land);
      set_fn(InstructionKind::Or, &Derived::compile_int_binary_op, IntBinaryOp::lor);
      set_fn(InstructionKind::Shl, &Derived::compile_int_binary_op, IntBinaryOp::shl);
      set_fn(InstructionKind::lShr, &Derived::compile_int_binary_op, IntBinaryOp::shr);
      set_fn(InstructionKind::aShr, &Derived::compile_int_binary_op, IntBinaryOp::ashr);
      set_fn(InstructionKind::Xor, &Derived::compile_int_binary_op, IntBinaryOp::lxor);
      set_fn(InstructionKind::Not, &Derived::compile_not);

      set_fn(InstructionKind::Ret, &Derived::compile_ret);
      set_fn(InstructionKind::Unreachable, &Derived::compile_unreachable);

      // Int cmp
      set_fn(InstructionKind::CMPeq, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPne, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPult, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPule, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPugt, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPuge, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPslt, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPsle, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPsgt, &Derived::compile_cmp);
      set_fn(InstructionKind::CMPsge, &Derived::compile_cmp);

      // Float cmp
      set_fn(InstructionKind::RealOEQ, &Derived::compile_fcmp, FloatCmpOp::OEQ);
      set_fn(InstructionKind::RealOGT, &Derived::compile_fcmp, FloatCmpOp::OGT);
      set_fn(InstructionKind::RealOGE, &Derived::compile_fcmp, FloatCmpOp::OGE);
      set_fn(InstructionKind::RealOLT, &Derived::compile_fcmp, FloatCmpOp::OLT);
      set_fn(InstructionKind::RealOLE, &Derived::compile_fcmp, FloatCmpOp::OLE);
      set_fn(InstructionKind::RealONE, &Derived::compile_fcmp, FloatCmpOp::ONE);
      set_fn(InstructionKind::RealORD, &Derived::compile_fcmp, FloatCmpOp::ORD);
      set_fn(InstructionKind::RealUNO, &Derived::compile_fcmp, FloatCmpOp::UNO);
      set_fn(InstructionKind::RealUEQ, &Derived::compile_fcmp, FloatCmpOp::UEQ);
      set_fn(InstructionKind::RealUGT, &Derived::compile_fcmp, FloatCmpOp::UGT);
      set_fn(InstructionKind::RealUGE, &Derived::compile_fcmp, FloatCmpOp::UGE);
      set_fn(InstructionKind::RealULT, &Derived::compile_fcmp, FloatCmpOp::ULT);
      set_fn(InstructionKind::RealULE, &Derived::compile_fcmp, FloatCmpOp::ULE);
      set_fn(InstructionKind::RealUNE, &Derived::compile_fcmp, FloatCmpOp::UNE);

      set_fn(InstructionKind::GEP, &Derived::compile_gep);
      set_fn(InstructionKind::PairGEP, &Derived::compile_gep);
      set_fn(InstructionKind::Store, &Derived::compile_store);
      set_fn(InstructionKind::Load, &Derived::compile_load);
      set_fn(InstructionKind::Copy, &Derived::compile_copy);
      set_fn(InstructionKind::Call, &Derived::compile_call);
      set_fn(InstructionKind::Invoke, &Derived::compile_invoke);
      set_fn(InstructionKind::LandingPad, &Derived::compile_landing_pad);
      set_fn(InstructionKind::Resume, &Derived::compile_resume);

      set_fn(InstructionKind::CondBr, &Derived::compile_condbr);
      set_fn(InstructionKind::Br, &Derived::compile_br);

      set_fn(InstructionKind::Switch, &Derived::compile_switch);
      set_fn(InstructionKind::Select, &Derived::compile_select);

      set_fn(InstructionKind::Cast, &Derived::compile_cast);
      set_fn(InstructionKind::Trunc, &Derived::compile_int_trunc);
      set_fn(InstructionKind::zExt, &Derived::compile_int_ext, /*sign=*/false);
      set_fn(InstructionKind::sExt, &Derived::compile_int_ext, /*sign=*/true);
      set_fn(InstructionKind::fTrunc, &Derived::compile_float_ext_trunc);
      set_fn(InstructionKind::fExt, &Derived::compile_float_ext_trunc);
      set_fn(InstructionKind::fTou, &Derived::compile_float_to_int, /*flags=sign,!sat*/0);
      set_fn(InstructionKind::fTos, &Derived::compile_float_to_int, /*flags=!sign,!sat*/1);
      set_fn(InstructionKind::fTou_sat, &Derived::compile_float_to_int, /*flags=!sign|sat*/0b10);
      set_fn(InstructionKind::fTos_sat, &Derived::compile_float_to_int, /*flags=sign|sat*/0b11);
      set_fn(InstructionKind::uTof, &Derived::compile_int_to_float, /*sign=*/false);
      set_fn(InstructionKind::sTof, &Derived::compile_int_to_float, /*sign=*/true);

      set_fn(InstructionKind::ctpop, &Derived::compile_ctpop);
      set_fn(InstructionKind::bswap, &Derived::compile_bswap);
      set_fn(InstructionKind::ctlz, &Derived::compile_ct_lz_tz, /*flags=leading*/0b00);
      set_fn(InstructionKind::ctlz_nonzero, &Derived::compile_ct_lz_tz, /*flags=leading,nonzero*/0b01);
      set_fn(InstructionKind::cttz, &Derived::compile_ct_lz_tz, /*flags=trailing*/0b10);
      set_fn(InstructionKind::cttz_nonzero, &Derived::compile_ct_lz_tz, /*flags=trailing,nonzero*/0b11);
      set_fn(InstructionKind::TlsAddr, &Derived::compile_tls_addr);
      set_fn(InstructionKind::rotl, &Derived::compile_rotate, /*right=*/0);
      set_fn(InstructionKind::rotr, &Derived::compile_rotate, /*right=*/1);
      set_fn(InstructionKind::funnel_shl, &Derived::compile_funnel_shift, /*right=*/0);
      set_fn(InstructionKind::funnel_shr, &Derived::compile_funnel_shift, /*right=*/1);
      set_fn(InstructionKind::sat_sadd, &Derived::compile_saturating_intrin, OverflowOp::sadd);
      set_fn(InstructionKind::sat_uadd, &Derived::compile_saturating_intrin, OverflowOp::uadd);
      set_fn(InstructionKind::sat_ssub, &Derived::compile_saturating_intrin, OverflowOp::ssub);
      set_fn(InstructionKind::sat_usub, &Derived::compile_saturating_intrin, OverflowOp::usub);

      set_fn(InstructionKind::Atomic_load, &Derived::compile_load_atomic);
      set_fn(InstructionKind::Atomic_store, &Derived::compile_store_atomic);
      set_fn(InstructionKind::Atomic_cmpxchg, &Derived::compile_cmpxchg);
      set_fn(InstructionKind::Atomic_rmw, &Derived::compile_atomicrmw);
      set_fn(InstructionKind::Atomic_fence, &Derived::compile_fence);

      set_fn(InstructionKind::Abort, &Derived::compile_abort);
      set_fn(InstructionKind::Pause, &Derived::compile_pause);
      set_fn(InstructionKind::rdtsc, &Derived::compile_rdtsc);
      set_fn(InstructionKind::rdtscp, &Derived::compile_rdtscp);
      set_fn(InstructionKind::xgetbv, &Derived::compile_xgetbv);

      // SIMD
      set_fn(InstructionKind::simd_splat, &Derived::compile_vector_splat);
      set_fn(InstructionKind::simd_extract, &Derived::compile_extract_element);
      set_fn(InstructionKind::simd_insert, &Derived::compile_insert_element);
      set_fn(InstructionKind::simd_shuffle, &Derived::compile_shuffle_vector);
      set_fn(InstructionKind::simd_select_bitmask, &Derived::compile_select_bitmask);
      set_fn(InstructionKind::simd_bitmask, &Derived::compile_vector_bitmask);

      set_fn(InstructionKind::simd_reduce_add_ordered, &Derived::compile_vector_reduce, ReduceOp::add | REDUCE_ORDERED);
      set_fn(InstructionKind::simd_reduce_mul_ordered, &Derived::compile_vector_reduce, ReduceOp::mul | REDUCE_ORDERED);
      set_fn(InstructionKind::simd_reduce_add_unordered, &Derived::compile_vector_reduce, ReduceOp::add);
      set_fn(InstructionKind::simd_reduce_mul_unordered, &Derived::compile_vector_reduce, ReduceOp::mul);
      set_fn(InstructionKind::simd_reduce_smin, &Derived::compile_vector_reduce, ReduceOp::smin);
      set_fn(InstructionKind::simd_reduce_umin, &Derived::compile_vector_reduce, ReduceOp::umin);
      set_fn(InstructionKind::simd_reduce_fmin, &Derived::compile_vector_reduce, ReduceOp::fmin);
      set_fn(InstructionKind::simd_reduce_smax, &Derived::compile_vector_reduce, ReduceOp::smax);
      set_fn(InstructionKind::simd_reduce_umax, &Derived::compile_vector_reduce, ReduceOp::umax);
      set_fn(InstructionKind::simd_reduce_fmax, &Derived::compile_vector_reduce, ReduceOp::fmax);
      set_fn(InstructionKind::simd_reduce_and, &Derived::compile_vector_reduce, ReduceOp::land);
      set_fn(InstructionKind::simd_reduce_or, &Derived::compile_vector_reduce, ReduceOp::lor);
      set_fn(InstructionKind::simd_reduce_xor, &Derived::compile_vector_reduce, ReduceOp::lxor);
      set_fn(InstructionKind::simd_reduce_any, &Derived::compile_vector_reduce, ReduceOp::any);
      set_fn(InstructionKind::simd_reduce_all, &Derived::compile_vector_reduce, ReduceOp::all);

      set_fn(InstructionKind::simd_gather, &Derived::compile_masked_mem, MaskedMemOp::gather);
      set_fn(InstructionKind::simd_scatter, &Derived::compile_masked_mem, MaskedMemOp::scatter);
      set_fn(InstructionKind::simd_masked_load, &Derived::compile_masked_mem, MaskedMemOp::load);
      set_fn(InstructionKind::simd_masked_store, &Derived::compile_masked_mem, MaskedMemOp::store);

      set_fn(InstructionKind::fAbs, &Derived::compile_fabs);
      set_fn(InstructionKind::fSqrt, &Derived::compile_fsqrt);
      set_fn(InstructionKind::fMin, &Derived::compile_fminmax, /*max=*/false);
      set_fn(InstructionKind::fMax, &Derived::compile_fminmax, /*max=*/true);
      set_fn(InstructionKind::copysign, &Derived::compile_copysign);
      set_fn(InstructionKind::clmul, &Derived::compile_clmul);
      set_fn(InstructionKind::crc32, &Derived::compile_crc32);
      set_fn(InstructionKind::sha, &Derived::compile_sha);
      set_fn(InstructionKind::psadbw, &Derived::compile_simd_reduce_pairs, /*op=*/0);
      set_fn(InstructionKind::pmaddwd, &Derived::compile_simd_reduce_pairs, /*op=*/1);
      set_fn(InstructionKind::pmaddubsw, &Derived::compile_simd_reduce_pairs, /*op=*/2);
      set_fn(InstructionKind::pmulhrsw, &Derived::compile_simd_reduce_pairs, /*op=*/3);
      set_fn(InstructionKind::simd_shift, &Derived::compile_simd_shift);
      set_fn(InstructionKind::simd_minmax, &Derived::compile_simd_minmax);
      set_fn(InstructionKind::simd_approx, &Derived::compile_simd_approx);
      set_fn(InstructionKind::simd_cmp, &Derived::compile_simd_cmp);
      set_fn(InstructionKind::simd_cvt, &Derived::compile_simd_cvt);

      return res;
    }();

    const IR::Instr instr = this->adaptor->get_instruction(inst_ref);
    const ValInfo val_info = this->adaptor->val_info(instr);
    assert(static_cast<size_t>(instr.kind()) < fns.size());
    const auto [compile_fn, arg] = fns[static_cast<std::size_t>(instr.kind())];
    return (derived()->*compile_fn)(inst_ref, val_info, arg);
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_ret(
    RustAdaptor::IRInstRef instr_ref, const ValInfo &, u64) {
    const IR::Instr instr = this->adaptor->get_instruction(instr_ref);

    typename Base::RetBuilder rb{*derived(), *derived()->cur_cc_assigner()};
    if (!(instr.num_ops() == 0)) {
      for (auto op: instr.ops()) {
        rb.add(op);
      }
    }
    rb.ret();
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_int_binary_op(
    RustAdaptor::IRInstRef instr_ref, const ValInfo &info, u64 op_val) {
    const IR::Instr instr = this->adaptor->get_instruction(instr_ref);

    IntBinaryOp op = typename IntBinaryOp::Value(op_val);
    auto parts = this->adaptor->val_parts(info);

    if (info.type == Type::i128) [[unlikely]] {
      return compile_int_binary_op_i128(instr_ref, info, op);
    }

    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, ValuePart &);
    static constexpr auto fns = []() constexpr {
      std::array<EncodeFnTy[12], IntBinaryOp::num_ops> res{};
      auto entry = [&res](IntBinaryOp op) { return res[op.index()]; };

#define FN_ENTRY_INT(op, fn)                                                   \
    entry(op)[1] = &Derived::encode_##fn##i##32;                                 \
    entry(op)[2] = &Derived::encode_##fn##i##64;
#define FN_ENTRY_VEC(op, fn, sign)                                             \
    entry(op)[3] = &Derived::encode_##fn##v8##sign##8;                           \
    entry(op)[4] = &Derived::encode_##fn##v4##sign##16;                          \
    entry(op)[5] = &Derived::encode_##fn##v2##sign##32;                          \
    entry(op)[6] = &Derived::encode_##fn##v16##sign##8;                          \
    entry(op)[7] = &Derived::encode_##fn##v8##sign##16;                          \
    entry(op)[8] = &Derived::encode_##fn##v4##sign##32;                          \
    entry(op)[9] = &Derived::encode_##fn##v2##sign##64;
#define FN_ENTRY(op, fn, sign) FN_ENTRY_INT(op, fn) FN_ENTRY_VEC(op, fn, sign)

      FN_ENTRY(IntBinaryOp::add, add, u)
      FN_ENTRY(IntBinaryOp::sub, sub, u)
      FN_ENTRY(IntBinaryOp::mul, mul, u)
      FN_ENTRY_INT(IntBinaryOp::udiv, udiv)
      FN_ENTRY_INT(IntBinaryOp::sdiv, sdiv)
      FN_ENTRY_INT(IntBinaryOp::urem, urem)
      FN_ENTRY_INT(IntBinaryOp::srem, srem)
      FN_ENTRY(IntBinaryOp::land, land, u)
      FN_ENTRY(IntBinaryOp::lxor, lxor, u)
      FN_ENTRY(IntBinaryOp::lor, lor, u)
      FN_ENTRY(IntBinaryOp::shl, shl, u)
      FN_ENTRY(IntBinaryOp::shr, shr, u)
      FN_ENTRY(IntBinaryOp::ashr, ashr, i)
#undef FN_ENTRY
#undef FN_ENTRY_VEC
#undef FN_ENTRY_INT

      // i1 is special.
      entry(IntBinaryOp::add)[10] = &Derived::encode_lxori32;
      entry(IntBinaryOp::add)[11] = &Derived::encode_lxori64;
      entry(IntBinaryOp::sub)[10] = &Derived::encode_lxori32;
      entry(IntBinaryOp::sub)[11] = &Derived::encode_lxori64;
      entry(IntBinaryOp::mul)[10] = &Derived::encode_landi32;
      entry(IntBinaryOp::mul)[11] = &Derived::encode_landi64;
      // udiv: x/1 = x; x/0 = UB => and is equivalent
      entry(IntBinaryOp::udiv)[10] = &Derived::encode_landi32;
      entry(IntBinaryOp::udiv)[11] = &Derived::encode_landi64;
      // sdiv: 0/-1 = 0; -1/-1 = UB; x/0 = UB => and is equivalent
      entry(IntBinaryOp::sdiv)[10] = &Derived::encode_landi32;
      entry(IntBinaryOp::sdiv)[11] = &Derived::encode_landi64;
      // urem/srem are always zero, but we have no encode function to return zero.
      // For now, keep them unassigned.
      entry(IntBinaryOp::land)[10] = &Derived::encode_landi32;
      entry(IntBinaryOp::land)[11] = &Derived::encode_landi64;
      entry(IntBinaryOp::lxor)[10] = &Derived::encode_lxori32;
      entry(IntBinaryOp::lxor)[11] = &Derived::encode_lxori64;
      entry(IntBinaryOp::lor)[10] = &Derived::encode_lori32;
      entry(IntBinaryOp::lor)[11] = &Derived::encode_lori64;
      // shl/lshr/ashr are always poison, so we could use any operation... for
      // now, keep them unassigned.

      return res;
    }();
    auto get_encode_fn =
        [op](Type bvt) -> std::pair<EncodeFnTy, bool> {
      static constexpr auto bvt_lut = []() consteval {
        using enum Type;
        std::array<u8, static_cast<unsigned>(Last)> res{};
        res[unsigned(Bool)] = 1;
        res[unsigned(i8)] = 1;
        res[unsigned(i16)] = 1;
        res[unsigned(i32)] = 1;
        res[unsigned(i64)] = 2;
        res[unsigned(v2i8)] = 3;
        res[unsigned(v4i8)] = 3;
        res[unsigned(v2i16)] = 4;
        res[unsigned(v8i8)] = 3;
        res[unsigned(v4i16)] = 4;
        res[unsigned(v2i32)] = 5;
        res[unsigned(v16i8)] = 6;
        res[unsigned(v8i16)] = 7;
        res[unsigned(v4i32)] = 8;
        res[unsigned(v2i64)] = 9;
        return res;
      }();
      unsigned ty_idx = bvt_lut[unsigned(bvt)];
      return {fns[op.index()][ty_idx], ty_idx < 3};
    };

    unsigned int_width = size_of_type(Base::adaptor->elem_type_of_ref(instr.result()));
    ValueRef lhs = this->val_ref(instr.op(0));
    ValueRef rhs = this->val_ref(instr.op(1));
    ValueRef res = this->result_ref(instr.result());

    auto handle_part = [this, int_width, op](EncodeFnTy encode_fn,
                                             bool is_scalar,
                                             ValuePartRef &&lhs_op,
                                             ValuePartRef &&rhs_op,
                                             ValuePartRef &res_op) {
      if (is_scalar) {
        if (op.is_symmetric() && lhs_op.is_const() && !rhs_op.is_const()) {
          // TODO(ts): this is a hack since the encoder can currently not do
          // commutable operations so we reorder immediates manually here
          std::swap(lhs_op, rhs_op);
        }

        // TODO(ts): optimize div/rem by constant to a shift?
        unsigned ext_width = tpde::util::align_up(int_width, 32);
        if (ext_width != int_width) {
          bool sext = op.is_signed();
          if (op.needs_lhs_ext()) {
            lhs_op = std::move(lhs_op).into_extended(sext, int_width, ext_width);
          }
          if (op.needs_rhs_ext()) {
            rhs_op = std::move(rhs_op).into_extended(sext, int_width, ext_width);
          }
        }
      }

      (derived()->*encode_fn)(std::move(lhs_op), std::move(rhs_op), res_op);
    };

    for (u32 i = 0, n = parts.count(); i != n; ++i) {
      const Type ty = parts.type(i);
      ValuePartRef res_part = res.part(i);
      if (auto [encode_fn, is_scalar] = get_encode_fn(ty); encode_fn) [[likely]] {
        handle_part(encode_fn, is_scalar, lhs.part(i), rhs.part(i), res_part);
        continue;
      }

      // This is a legal vector type for which we don't have an encode function.
      // Extract elements individually and use scalar functions.
      if (!is_vector(ty)) {
        return false;
      }

      auto [elem_cnt, elem_ty] = vector_info(ty);
      auto [elem_encode_fn, is_scalar] = get_encode_fn(elem_ty);
      assert(is_scalar && "vector element must be a scalar type");
      if (!elem_encode_fn) {
        return false;
      }

      tpde::RegBank bank = reg_bank_of_type(elem_ty);
      for (u32 j = 0; j != elem_cnt; ++j) {
        u32 elem_idx = i * elem_cnt + j;
        ValuePartRef e_res{this, bank};
        ValuePartRef e_lhs{this, bank};
        ValuePartRef e_rhs{this, bank};
        // TODO: we might pass the last element as owned. But this code is
        // fallback only, so don't bother optimizing.
        ValueRef lhs_unowned = lhs.disowned();
        ValueRef rhs_unowned = rhs.disowned();
        derived()->extract_element(lhs_unowned, elem_idx, elem_ty, e_lhs);
        derived()->extract_element(rhs_unowned, elem_idx, elem_ty, e_rhs);
        handle_part(elem_encode_fn, true, std::move(e_lhs), std::move(e_rhs), e_res);
        // insert_element always treats res as unowned.
        derived()->insert_element(res, elem_idx, elem_ty, std::move(e_res));
      }
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_int_binary_op_i128(RustAdaptor::IRInstRef ref, const ValInfo &,
    IntBinaryOp op) {
    const IR::Instr inst = this->adaptor->get_instruction(ref);

    const unsigned int_width = size_of_type(this->adaptor->type_of_ref(inst.result()));
    assert(int_width > 64 && int_width <= 128);
    auto lhs_op = inst.op(0);
    auto rhs_op = inst.op(1);

    auto res = this->result_ref(inst.result());

    if (op.is_div() || op.is_rem()) {
      LibFunc lf;
      if (op.is_div()) {
        lf = op.is_signed() ? LibFunc::divti3 : LibFunc::udivti3;
      } else {
        lf = op.is_signed() ? LibFunc::modti3 : LibFunc::umodti3;
      }

      if (int_width != 128) {
        return false; // TODO: extend parameters
      }

      std::array<IRValueRef, 2> args{lhs_op, rhs_op};
      derived()->create_helper_call(args, &res, get_libfunc_sym(lf));
      return true;
    }

    auto lhs = this->val_ref(lhs_op);
    auto rhs = this->val_ref(rhs_op);

    // Use has_assignment as proxy for not being a constant.
    if (op.is_symmetric() && !lhs.has_assignment() && rhs.has_assignment()) {
      // TODO(ts): this is a hack since the encoder can currently not do
      // commutable operations so we reorder immediates manually here
      std::swap(lhs, rhs);
    }

    if (op.is_shift()) {
      ValuePartRef lhs_hi = lhs.part(1);
      if (int_width != 128 && op.needs_lhs_ext()) {
        bool sext = op.is_signed(); // Essentially just ashr.
        lhs_hi = std::move(lhs_hi).into_extended(sext, int_width - 64, 64);
      }

      ValuePartRef shift_amt = rhs.part(0);
      if (shift_amt.is_const()) {
        u64 imm1 = shift_amt.const_data()[0] & 0b111'1111; // amt
        if (imm1 < 64) {
          u64 imm2 = (64 - imm1) & 0b11'1111; // iamt
          if (op == IntBinaryOp::shl) {
            derived()->encode_shli128_lt64(
                lhs.part(0),
                std::move(lhs_hi),
                ValuePartRef(this, imm1, 1, Config::GP_BANK),
                ValuePartRef(this, imm2, 1, Config::GP_BANK),
                res.part(0),
                res.part(1));
          } else if (op == IntBinaryOp::shr) {
            derived()->encode_shri128_lt64(
                lhs.part(0),
                std::move(lhs_hi),
                ValuePartRef(this, imm1, 1, Config::GP_BANK),
                ValuePartRef(this, imm2, 1, Config::GP_BANK),
                res.part(0),
                res.part(1));
          } else {
            assert(op == IntBinaryOp::ashr);
            derived()->encode_ashri128_lt64(
                lhs.part(0),
                std::move(lhs_hi),
                ValuePartRef(this, imm1, 1, Config::GP_BANK),
                ValuePartRef(this, imm2, 1, Config::GP_BANK),
                res.part(0),
                res.part(1));
          }
        } else if (imm1 == 64) {
          // For shifts by 64, we just need to move one part to another.
          if (op == IntBinaryOp::shl) {
            res.part(0).set_value(ValuePartRef(this, 0, 8, Config::GP_BANK));
            res.part(1).set_value(lhs.part(0));
          } else if (op == IntBinaryOp::shr) {
            res.part(0).set_value(std::move(lhs_hi));
            res.part(1).set_value(ValuePartRef(this, 0, 8, Config::GP_BANK));
          } else {
            assert(op == IntBinaryOp::ashr);
            (void)lhs_hi.cur_reg_or_load(); // Force into reg for get_unowned_ref.
            derived()->encode_fill_with_sign64(lhs_hi.get_unowned_ref(),
                                               res.part(1));
            res.part(0).set_value(std::move(lhs_hi));
          }
        } else {
          imm1 -= 64;
          if (op == IntBinaryOp::shl) {
            derived()->encode_shli128_ge64(
                lhs.part(0),
                ValuePartRef(this, imm1, 1, Config::GP_BANK),
                res.part(0),
                res.part(1));
          } else if (op == IntBinaryOp::shr) {
            derived()->encode_shri128_ge64(
                std::move(lhs_hi),
                ValuePartRef(this, imm1, 1, Config::GP_BANK),
                res.part(0),
                res.part(1));
          } else {
            assert(op == IntBinaryOp::ashr);
            derived()->encode_ashri128_ge64(
                std::move(lhs_hi),
                ValuePartRef(this, imm1, 1, Config::GP_BANK),
                res.part(0),
                res.part(1));
          }
        }
      } else {
        if (op == IntBinaryOp::shl) {
          derived()->encode_shli128(lhs.part(0),
                                    std::move(lhs_hi),
                                    std::move(shift_amt),
                                    res.part(0),
                                    res.part(1));
        } else if (op == IntBinaryOp::shr) {
          derived()->encode_shri128(lhs.part(0),
                                    std::move(lhs_hi),
                                    std::move(shift_amt),
                                    res.part(0),
                                    res.part(1));
        } else {
          assert(op == IntBinaryOp::ashr);
          derived()->encode_ashri128(lhs.part(0),
                                     std::move(lhs_hi),
                                     std::move(shift_amt),
                                     res.part(0),
                                     res.part(1));
        }
      }
    } else {
      using EncodeFnTy = bool (Derived::*)(GenericValuePart &&,
                                           GenericValuePart &&,
                                           GenericValuePart &&,
                                           GenericValuePart &&,
                                           ValuePart &&,
                                           ValuePart &&);
      static const std::array<EncodeFnTy, 10> encode_ptrs = {
          {
           &Derived::encode_addi128,
           &Derived::encode_subi128,
           &Derived::encode_muli128,
           nullptr, // division/remainder is a libcall
              nullptr, // division/remainder is a libcall
              nullptr, // division/remainder is a libcall
              nullptr, // division/remainder is a libcall
              &Derived::encode_landi128,
           &Derived::encode_lori128,
           &Derived::encode_lxori128,
           }
      };

      (derived()->*(encode_ptrs[op.index()]))(lhs.part(0),
                                              lhs.part(1),
                                              rhs.part(0),
                                              rhs.part(1),
                                              res.part(0),
                                              res.part(1));
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_float_binary_op(
    RustAdaptor::IRInstRef inst, const ValInfo &val_info, u64 op) {
    const IR::Instr finstr = this->adaptor->get_instruction(inst);

    auto lhs = this->val_ref(finstr.op(0));
    auto rhs = this->val_ref(finstr.op(1));
    ValueRef res = this->result_ref(finstr.result());

    if (op == FloatBinaryOp::rem) {
      LibFunc lf;
      switch (val_info.type) {
        using enum Type;
        case f32: lf = LibFunc::fmodf;
          break;
        case f64: lf = LibFunc::fmod;
          break;
        default: return false;
      }

      auto cb = derived()->create_call_builder();
      cb->add_arg(lhs.part(0), tpde::CCAssignment{});
      cb->add_arg(rhs.part(0), tpde::CCAssignment{});
      cb->call(get_libfunc_sym(lf));
      cb->add_ret(res);
      return true;
    }

    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, ValuePart &&);
    auto get_encode_fn = [op](Type ty) -> EncodeFnTy {
#define FN_ENTRY(ty)                                                           \
      switch (op) {                                                            \
        using enum FloatBinaryOp::Value;                                       \
        case add: return &Derived::encode_add##ty;                             \
        case sub: return &Derived::encode_sub##ty;                             \
        case mul: return &Derived::encode_mul##ty;                             \
        case div: return &Derived::encode_div##ty;                             \
        default: TPDE_UNREACHABLE("invalid FloatBinaryOp");                     \
      }
      switch (ty) {
        using enum Type;
        case f32: FN_ENTRY(f32)
        case f64: FN_ENTRY(f64)
        case v2f32: FN_ENTRY(v2f32)
        case v4f32: FN_ENTRY(v4f32)
        case v2f64: FN_ENTRY(v2f64)
        default: return nullptr;
      }
#undef FN_ENTRY
    };

    // Vectors wider than 128 bit consist of multiple parts.
    auto parts = this->adaptor->val_parts(val_info);
    for (u32 i = 0, n = parts.count(); i != n; ++i) {
      EncodeFnTy encode_fn = get_encode_fn(parts.type(i));
      if (!encode_fn) {
        return false;
      }
      (derived()->*encode_fn)(lhs.part(i), rhs.part(i), res.part(i));
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_overflowable(RustAdaptor::IRInstRef instr,
                                                                        const ValInfo &info, u64 op) {
    // Not a terminator, so the next instruction is still in the same block
    {
      const IR::Instr pot_overflow = this->adaptor->get_instruction(instr + 1);
      if (pot_overflow.kind() == InstructionKind::OverflowCheck) {
        const IR::Instr inst = this->adaptor->get_instruction(instr);
        if (!compile_overflow(inst, pot_overflow)) {
          return false;
        }

        // Fusion creates errors for i128 as the generated instruction before may not give a clear overflow flag
        const bool flags_valid = this->adaptor->type_of_ref(inst.op(0)) != Type::i128;
        if (flags_valid) {
          const IR::Instr pot_condbr = this->adaptor->get_instruction(instr + 2);
          if (pot_condbr.kind() == InstructionKind::CondBr && pot_overflow.result() == pot_condbr.op(0)) {
            assert(this->analyzer.liveness_info(this->adaptor->val_local_idx(pot_overflow.result())).ref_count == 2);
            this->adaptor->next_fused = true;
            // We can drop the register used for the overflow check
            this->val_ref(pot_overflow.result()).reset();

            bool is_signed = pot_overflow.op(0).content();
            return derived()->compile_overflow_jump(pot_condbr, inst.kind(), is_signed);
          }
        }
        return true;
      }
    }

    return this->compile_int_binary_op(instr, info, op);
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_overflow(IR::Instr op_instr, IR::Instr of_instr) {
    ValueRef lhs = this->val_ref(op_instr.op(0));
    ValueRef rhs = this->val_ref(op_instr.op(1));
    ValueRef res = this->result_ref(op_instr.result());
    ValueRef of_res = this->result_ref(of_instr.result());

    OverflowOp op;
    bool is_signed = of_instr.op(0).content();
    switch (op_instr.kind()) {
      case InstructionKind::Add:
        op = is_signed ? OverflowOp::sadd : OverflowOp::uadd;
        break;
      case InstructionKind::Sub:
        op = is_signed ? OverflowOp::ssub : OverflowOp::usub;
        break;
      case InstructionKind::Mul:
        op = is_signed ? OverflowOp::smul : OverflowOp::umul;
        break;
      default:
        assert(false && "Only support integer types");
    }

    const Type ty = this->adaptor->type_of_ref(op_instr.op(0));
    switch (ty) {
      using enum Type;
      case i8:
      case i16:
      case i32:
      case i64:
      case i128:
        break;
      default:
        assert(false && "Only support integer types");
    }
    const auto width = size_of_type(ty);

    if (width == 128) {
      if (!derived()->handle_overflow_intrin_128(op,
                                                       lhs.part(0),
                                                       lhs.part(1),
                                                       rhs.part(0),
                                                       rhs.part(1),
                                                       res.part(0),
                                                       res.part(1),
                                                       of_res.part(0))) {
        return false;
      }
      return true;
    }

    u32 width_idx = 0;
    switch (width) {
      case 8: width_idx = 0;
        break;
      case 16: width_idx = 1;
        break;
      case 32: width_idx = 2;
        break;
      case 64: width_idx = 3;
        break;
      default: return false;
    }

    using EncodeFnTy = bool (Derived::*)(
      GenericValuePart &&, GenericValuePart &&, ValuePart &&, ValuePart &&);
    std::array<std::array<EncodeFnTy, 4>, 6> encode_fns = {
      {
        {
          &Derived::encode_of_add_u8,
          &Derived::encode_of_add_u16,
          &Derived::encode_of_add_u32,
          &Derived::encode_of_add_u64
        },
        {
          &Derived::encode_of_add_i8,
          &Derived::encode_of_add_i16,
          &Derived::encode_of_add_i32,
          &Derived::encode_of_add_i64
        },
        {
          &Derived::encode_of_sub_u8,
          &Derived::encode_of_sub_u16,
          &Derived::encode_of_sub_u32,
          &Derived::encode_of_sub_u64
        },
        {
          &Derived::encode_of_sub_i8,
          &Derived::encode_of_sub_i16,
          &Derived::encode_of_sub_i32,
          &Derived::encode_of_sub_i64
        },
        {
          &Derived::encode_of_mul_u8,
          &Derived::encode_of_mul_u16,
          &Derived::encode_of_mul_u32,
          &Derived::encode_of_mul_u64
        },
        {
          &Derived::encode_of_mul_i8,
          &Derived::encode_of_mul_i16,
          &Derived::encode_of_mul_i32,
          &Derived::encode_of_mul_i64
        },
      }
    };

    EncodeFnTy encode_fn = encode_fns[op][width_idx];
    (derived()->*encode_fn)(lhs.part(0), rhs.part(0), res.part(0), of_res.part(0));
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_saturating_intrin(RustAdaptor::IRInstRef inst_ref, const ValInfo &,
    u64 op) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);

    const Type ty = this->adaptor->type_of_ref(inst.result());

    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, ValuePart &);
    // fns[op][width]
    static constexpr std::array<std::array<EncodeFnTy, 4>, 4> encode_fns{
      {
        {&Derived::encode_sat_add_u8,
         &Derived::encode_sat_add_u16,
         &Derived::encode_sat_add_u32,
         &Derived::encode_sat_add_u64},
        {&Derived::encode_sat_add_i8,
         &Derived::encode_sat_add_i16,
         &Derived::encode_sat_add_i32,
         &Derived::encode_sat_add_i64},
        {&Derived::encode_sat_sub_u8,
         &Derived::encode_sat_sub_u16,
         &Derived::encode_sat_sub_u32,
         &Derived::encode_sat_sub_u64},
        {&Derived::encode_sat_sub_i8,
         &Derived::encode_sat_sub_i16,
         &Derived::encode_sat_sub_i32,
         &Derived::encode_sat_sub_i64},
    }};

    const Type elem_ty = is_vector(ty) ? vector_info(ty).second : ty;
    if (elem_ty == Type::i128) {
      if (is_vector(ty)) {
        return false;
      }
      using EncodeFn128Ty = bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, GenericValuePart &&,
                                              GenericValuePart &&, ValuePart &, ValuePart &);
      static constexpr std::array<EncodeFn128Ty, 4> encode_fns_128{
        &Derived::encode_sat_add_u128,
        &Derived::encode_sat_add_i128,
        &Derived::encode_sat_sub_u128,
        &Derived::encode_sat_sub_i128,
      };

      ValueRef lhs = this->val_ref(inst.op(0));
      ValueRef rhs = this->val_ref(inst.op(1));
      ValueRef res = this->result_ref(inst.result());
      ValuePartRef res_lo = res.part(0);
      ValuePartRef res_hi = res.part(1);
      return (derived()->*encode_fns_128[static_cast<u32>(op)])(lhs.part(0), lhs.part(1), rhs.part(0), rhs.part(1),
                                                               res_lo, res_hi);
    }

    u32 width_idx = 0;
    switch (size_of_type(elem_ty)) {
      case 8: width_idx = 0; break;
      case 16: width_idx = 1; break;
      case 32: width_idx = 2; break;
      case 64: width_idx = 3; break;
      default: return false;
    }

    EncodeFnTy fn = encode_fns[static_cast<u32>(op)][width_idx];
    if (is_vector(ty)) {
      map_elements(inst.result(), [&](u32, ValuePartRef &out, ValuePartRef &&l, ValuePartRef &&r) {
        (derived()->*fn)(std::move(l), std::move(r), out);
      }, inst.op(0), inst.op(1));
      return true;
    }

    ValueRef lhs = this->val_ref(inst.op(0));
    ValueRef rhs = this->val_ref(inst.op(1));
    ValueRef res = this->result_ref(inst.result());
    ValuePartRef res_part = res.part(0);
    return (derived()->*fn)(lhs.part(0), rhs.part(0), res_part);
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_gep(
    RustAdaptor::IRInstRef inst, const ValInfo &, u64) {
    // operands:
    // base - ptr
    // scale - raw
    // index - val or const

    RustAdaptor::IRInstRef gep_ref = inst;
    const IR::Instr gep = this->adaptor->get_instruction(inst);

    GenericValuePart addr = typename GenericValuePart::Expr{};
    {
      ValueRef index_vr{this};
      ValuePartRef index_vp{this};
      auto &expr = std::get<typename GenericValuePart::Expr>(addr.state);

      // Kept separate from expr.disp, we don't want to fold the displacement
      // whenever we add an index. Indices are sign-extended, but we must use an
      // unsigned integer here to correctly handle overflows.
      u64 displacement = 0;
      // If set, the base is actually a stack variable reference and expr.base is
      // still uninitialized.
      bool base_is_stack_var = false;

      auto [ptr_ref, base] = this->val_ref_single(gep.op(0));
      if (base.has_assignment() && base.assignment().is_stack_variable()) {
        base_is_stack_var = true;
      } else {
        expr.base = base.load_to_reg();
        if (base.can_salvage()) {
          expr.base = ScratchReg{this};
          std::get<ScratchReg>(expr.base).alloc_specific(base.salvage());
        }
      }

      // The instruction following the last fused GEP, if it might be fusable.
      {
        const u64 scale = gep.op(1).content();

        const IRValueRef idx = gep.op(2);
        if (idx.is_const()) {
          // Constant index: fold into the displacement.
          const Const imm = this->adaptor->const_value(idx);
          displacement += static_cast<u64>(scale) * imm.data2;
        } else if (scale == 0) {
          // The index doesn't contribute anything, but we still have to
          // reference it for the reference counting to stay correct.
          (void) this->val_ref(idx);
        } else {
          if (base_is_stack_var) {
            addr = derived()->create_addr_for_alloca(base.assignment());
            assert(addr.is_expr());
            displacement += expr.disp;
            expr.disp = 0;
            base_is_stack_var = false;
          }

          if (expr.scale) {
            // We already have an index; materialize the current address
            // expression into a register and use it as the new base.
            derived()->gval_expr_as_reg(addr);
            index_vp.reset();
            index_vr.reset();
            base.reset();
            ptr_ref.reset();

            ScratchReg new_base = std::move(std::get<ScratchReg>(addr.state));
            addr = typename GenericValuePart::Expr{};
            expr.base = std::move(new_base);
          }

          const unsigned idx_width = size_of_type(this->adaptor->type_of_ref(idx));
          index_vr = this->val_ref(idx);
          if (idx_width != 64) {
            index_vp = index_vr.part(0).into_extended(true, idx_width, 64);
          } else {
            index_vp = index_vr.part(0);
          }
          if (index_vp.can_salvage()) {
            expr.index = ScratchReg{this};
            std::get<ScratchReg>(expr.index).alloc_specific(index_vp.salvage());
          } else {
            expr.index = index_vp.load_to_reg();
          }

          expr.scale = scale;
        }
      }

      std::optional<IR::Instr> next_val;
      while (true) {
        // The definition itself counts as one reference.
        const auto local_idx = this->adaptor->val_local_idx(gep.result());
        if (this->analyzer.liveness_info(local_idx).ref_count > 2)
          break;

        // A gep is not a terminator, so the next instruction is still in the same block
        next_val.emplace(this->adaptor->get_instruction(gep_ref + 1));
        break;
      }

      if (base_is_stack_var) {
        if (!next_val) {
          // Create a new stack variable reference to avoid materializing this
          // simple addition.
          (void) this->result_ref_stack_slot(
            gep.result(), base.assignment(), displacement);
          return true;
        }

        addr = derived()->create_addr_for_alloca(base.assignment());
        expr.disp += displacement;
      } else {
        expr.disp = displacement;
      }

      if (next_val) {
        if (next_val->is(InstructionKind::Store) &&
            next_val->op(1) == gep.result()) {
          this->adaptor->next_fused = true;
          return compile_store_generic(*next_val, std::move(addr));
        }
        if (next_val->is(InstructionKind::Load) &&
            next_val->op(0) == gep.result()) {
          this->adaptor->next_fused = true;
          return compile_load_generic(*next_val, std::move(addr));
        }
      }
    }

    auto [res_vr, res_ref] = this->result_ref_single(gep.result());

    AsmReg res_reg = derived()->gval_expr_as_reg(addr);
    if (auto *op_reg = std::get_if<ScratchReg>(&addr.state)) {
      res_ref.set_value(std::move(*op_reg));
    } else {
      derived()->mov(res_ref.alloc_reg(), res_reg, 8);
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_store(
    RustAdaptor::IRInstRef inst, const ValInfo &, u64) {
    const IR::Instr storei = this->adaptor->get_instruction(inst);

    auto [_, ptr_ref] = this->val_ref_single(storei.op(1));
    if (ptr_ref.has_assignment() && ptr_ref.assignment().is_stack_variable()) {
      GenericValuePart addr =
          derived()->create_addr_for_alloca(ptr_ref.assignment());

      return compile_store_generic(storei, std::move(addr));
    }
    return compile_store_generic(storei, std::move(ptr_ref));
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_store_generic(
    IR::Instr storei, GenericValuePart &&ptr_op) {
    const auto op_val = storei.op(0);
    auto op_ref = this->val_ref(op_val);

    Type ty = this->adaptor->type_of_ref(op_val);

    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&);
    static constexpr auto int_fns = []() consteval {
      std::array<EncodeFnTy, 8> res{};
      res[0] = &Derived::encode_storei8;
      res[1] = &Derived::encode_storei16;
      res[2] = &Derived::encode_storei24;
      res[3] = &Derived::encode_storei32;
      res[4] = &Derived::encode_storei40;
      res[5] = &Derived::encode_storei48;
      res[6] = &Derived::encode_storei56;
      res[7] = &Derived::encode_storei64;
      return res;
    }();

    switch (ty) {
      using enum Type;
      case Bool:
      case i8:
      case i16:
      case i32:
      case i64:
      case ptr: {
        const auto num_bytes = size_of_type(ty) / 8;
        EncodeFnTy fn = int_fns[num_bytes - 1];
        (derived()->*fn)(std::move(ptr_op), op_ref.part(0));
        return true;
      }
      case i128: {
        derived()->encode_storei128(std::move(ptr_op), op_ref.part(0), op_ref.part(1));
        return true;
      }
      case f32:
      case v4i8:
      case v2i16: {
        derived()->encode_storef32(std::move(ptr_op), op_ref.part(0));
        return true;
      }
      case v2i8: {
        // Only lowest 2 bytes of XMM contain actual data
        ValuePartRef val = op_ref.part(0);
        ValuePartRef tmp{this, Config::GP_BANK};
        derived()->mov(tmp.alloc_reg(), val.load_to_reg(), 4);
        derived()->encode_storei16(std::move(ptr_op), std::move(tmp));
        return true;
      }
      case f64:
      case v8i8:
      case v4i16:
      case v2i32:
      case v2f32: {
        derived()->encode_storef64(std::move(ptr_op), op_ref.part(0));
        return true;
      }
      case v16i8:
      case v8i16:
      case v4i32:
      case v2i64:
      case v4f32:
      case v2f64: {
        derived()->encode_storev128(std::move(ptr_op), op_ref.part(0));
        return true;
      }

      default:
        if (!is_vector(ty)) {
          return false;
        }
        break;
    }

    // Vector split into multiple parts, store them one after another.
    auto parts = this->adaptor->val_parts(ty);
    AsmReg ptr_reg = this->gval_as_reg(ptr_op);
    i32 off = 0;
    for (u32 i = 0, n = parts.count(); i != n; ++i) {
      const Type part_ty = parts.type(i);
      auto part_addr = typename GenericValuePart::Expr{ptr_reg, off};
      if (size_of_type(part_ty) == 128) {
        derived()->encode_storev128(std::move(part_addr), op_ref.part(i));
      } else {
        derived()->encode_store_elem(std::move(part_addr), part_ty, op_ref.part(i));
      }
      off += size_of_type(part_ty) / 8;
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_store_atomic(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr instr = this->adaptor->get_instruction(inst_ref);

    auto [_, ptr_ref] = this->val_ref_single(instr.op(1));
    GenericValuePart addr;
    if (ptr_ref.has_assignment() && ptr_ref.assignment().is_stack_variable()) {
      addr = derived()->create_addr_for_alloca(ptr_ref.assignment());
    } else {
      addr = std::move(ptr_ref);
    }

    const Type ty = this->adaptor->type_of_ref(instr.op(0));
    u32 width = size_of_type(ty);
    assert(width == 8 || width == 16 || width == 32 || width == 64);

    const auto order = static_cast<AtomicOrdering>(instr.op(2).content());
    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&);
    EncodeFnTy encode_fn = nullptr;
    if (order == AtomicOrdering::Monotonic) {
      switch (width) {
      case 8: encode_fn = &Derived::encode_atomic_store_u8_mono; break;
      case 16: encode_fn = &Derived::encode_atomic_store_u16_mono; break;
      case 32: encode_fn = &Derived::encode_atomic_store_u32_mono; break;
      case 64: encode_fn = &Derived::encode_atomic_store_u64_mono; break;
      default: TPDE_UNREACHABLE("invalid size");
      }
    } else if (order == AtomicOrdering::Release) {
      switch (width) {
      case 8: encode_fn = &Derived::encode_atomic_store_u8_rel; break;
      case 16: encode_fn = &Derived::encode_atomic_store_u16_rel; break;
      case 32: encode_fn = &Derived::encode_atomic_store_u32_rel; break;
      case 64: encode_fn = &Derived::encode_atomic_store_u64_rel; break;
      default: TPDE_UNREACHABLE("invalid size");
      }
    } else {
      assert(order == AtomicOrdering::SequentiallyConsistent);
      switch (width) {
      case 8: encode_fn = &Derived::encode_atomic_store_u8_seqcst; break;
      case 16: encode_fn = &Derived::encode_atomic_store_u16_seqcst; break;
      case 32: encode_fn = &Derived::encode_atomic_store_u32_seqcst; break;
      case 64: encode_fn = &Derived::encode_atomic_store_u64_seqcst; break;
      default: TPDE_UNREACHABLE("invalid size");
      }
    }

    auto op_ref = this->val_ref(instr.op(0));
    if (!(derived()->*encode_fn)(std::move(addr), op_ref.part(0))) {
      return false;
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_load(
    RustAdaptor::IRInstRef inst, const ValInfo &, u64) {
    const IR::Instr loadi = this->adaptor->get_instruction(inst);

    auto [_, ptr_ref] = this->val_ref_single(loadi.op(0));
    if (ptr_ref.has_assignment() && ptr_ref.assignment().is_stack_variable()) {
      GenericValuePart addr =
          derived()->create_addr_for_alloca(ptr_ref.assignment());

      return compile_load_generic(loadi, std::move(addr));
    }
    return compile_load_generic(loadi, std::move(ptr_ref));
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_copy(RustAdaptor::IRInstRef inst, const ValInfo &, u64) {
    const IR::Instr copy = this->adaptor->get_instruction(inst);
    using Expr = typename GenericValuePart::Expr;

    const auto size_op = copy.op(2);
    assert(size_op.is_const());
    const u64 size = this->adaptor->const_value(size_op).data2;

    auto [dst_ref, dst_ptr] = this->val_ref_single(copy.op(0));
    auto [src_ref, src_ptr] = this->val_ref_single(copy.op(1));
    auto addr_of = [&](ValuePartRef &ptr) -> GenericValuePart {
      if (ptr.has_assignment() && ptr.assignment().is_stack_variable()) {
        return derived()->create_addr_for_alloca(ptr.assignment());
      }
      return std::move(ptr);
    };
    GenericValuePart dst_addr = addr_of(dst_ptr);
    GenericValuePart src_addr = addr_of(src_ptr);
    const AsmReg dst = this->gval_as_reg(dst_addr);
    const AsmReg src = this->gval_as_reg(src_addr);

    u64 off = 0;
    for (; size - off >= 16; off += 16) {
      ValuePartRef tmp{this, Config::FP_BANK};
      derived()->encode_loadv128(Expr{src, static_cast<i64>(off)}, tmp);
      derived()->encode_storev128(Expr{dst, static_cast<i64>(off)}, std::move(tmp));
    }
    for (; size - off >= 8; off += 8) {
      ValuePartRef tmp{this, Config::GP_BANK};
      derived()->encode_loadi64(Expr{src, static_cast<i64>(off)}, tmp);
      derived()->encode_storei64(Expr{dst, static_cast<i64>(off)}, std::move(tmp));
    }
    for (; size - off >= 4; off += 4) {
      ValuePartRef tmp{this, Config::GP_BANK};
      derived()->encode_loadi32_zext(Expr{src, static_cast<i64>(off)}, tmp);
      derived()->encode_storei32(Expr{dst, static_cast<i64>(off)}, std::move(tmp));
    }
    for (; size - off >= 2; off += 2) {
      ValuePartRef tmp{this, Config::GP_BANK};
      derived()->encode_loadi16_zext(Expr{src, static_cast<i64>(off)}, tmp);
      derived()->encode_storei16(Expr{dst, static_cast<i64>(off)}, std::move(tmp));
    }
    for (; size - off >= 1; off += 1) {
      ValuePartRef tmp{this, Config::GP_BANK};
      derived()->encode_loadi8_zext(Expr{src, static_cast<i64>(off)}, tmp);
      derived()->encode_storei8(Expr{dst, static_cast<i64>(off)}, std::move(tmp));
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_load_generic(
    IR::Instr loadi, GenericValuePart &&ptr_op) {
    Type ty = this->adaptor->type_of_ref(loadi.result());

    using EncodeFnTy = bool (Derived::*)(GenericValuePart &&, ValuePart &&);
    static constexpr auto int_fns = []() consteval {
      std::array<EncodeFnTy[2], 8> res{};
      res[0][0] = &Derived::encode_loadi8_zext;
      res[0][1] = &Derived::encode_loadi8_sext;
      res[1][0] = &Derived::encode_loadi16_zext;
      res[1][1] = &Derived::encode_loadi16_sext;
      res[2][0] = &Derived::encode_loadi24;
      res[3][0] = &Derived::encode_loadi32_zext;
      res[3][1] = &Derived::encode_loadi32_sext;
      res[4][0] = &Derived::encode_loadi40;
      res[5][0] = &Derived::encode_loadi48;
      res[6][0] = &Derived::encode_loadi56;
      res[7][0] = &Derived::encode_loadi64;
      return res;
    }();

    bool sext = false;
    switch (ty) {
      using enum Type;
      case Bool:
      case i8:
      case i16:
      case i32:
      case i64:
      case ptr: {
        const auto num_bytes = size_of_type(ty) / 8;
        EncodeFnTy fn = int_fns[num_bytes - 1][sext];

        (derived()->*fn)(std::move(ptr_op), this->result_ref(loadi.result()).part(0));
        return true;
      }
      case i128: {
        ValueRef res = this->result_ref(loadi.result());
        derived()->encode_loadi128(std::move(ptr_op), res.part(0), res.part(1));
        return true;
      }
      case f32:
      case v4i8:
      case v2i16: {
        derived()->encode_loadf32(std::move(ptr_op),
                                  this->result_ref(loadi.result()).part(0));
        return true;
      }
      case v2i8: {
        ValuePartRef tmp{this, Config::GP_BANK};
        derived()->encode_loadi16_zext(std::move(ptr_op), tmp);
        ValuePartRef res = this->result_ref(loadi.result()).part(0);
        derived()->mov(res.alloc_reg(), tmp.has_reg() ? tmp.cur_reg() : tmp.load_to_reg(), 4);
        return true;
      }
      case v8i8:
      case v4i16:
      case v2i32:
      case v2f32:
      case f64: {
        derived()->encode_loadf64(std::move(ptr_op),
                                  this->result_ref(loadi.result()).part(0));
        return true;
      }
      case v16i8:
      case v8i16:
      case v4i32:
      case v2i64:
      case v4f32:
      case v2f64: {
        derived()->encode_loadv128(std::move(ptr_op),
                                   this->result_ref(loadi.result()).part(0));
        return true;
      }

      default:
        if (!is_vector(ty)) {
          TPDE_FATAL("Unsupported type for loadi");
        }
        break;
    }

    // Vector split into multiple parts, load them one after another.
    auto parts = this->adaptor->val_parts(ty);
    AsmReg ptr_reg = this->gval_as_reg(ptr_op);
    ValueRef res = this->result_ref(loadi.result());
    i32 off = 0;
    for (u32 i = 0, n = parts.count(); i != n; ++i) {
      const Type part_ty = parts.type(i);
      auto part_addr = typename GenericValuePart::Expr{ptr_reg, off};
      if (size_of_type(part_ty) == 128) {
        derived()->encode_loadv128(std::move(part_addr), res.part(i));
      } else {
        ValuePartRef part = res.part(i);
        derived()->encode_load_elem(std::move(part_addr), part_ty, part);
      }
      off += size_of_type(part_ty) / 8;
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_load_atomic(RustAdaptor::IRInstRef instr_ref, const ValInfo &, u64) {
    const IR::Instr instr = this->adaptor->get_instruction(instr_ref);

    auto [_, ptr_ref] = this->val_ref_single(instr.op(0));
    GenericValuePart addr;
    if (ptr_ref.has_assignment() && ptr_ref.assignment().is_stack_variable()) {
      addr = derived()->create_addr_for_alloca(ptr_ref.assignment());
    } else {
      addr = std::move(ptr_ref);
    }

    const Type ty = this->adaptor->type_of_ref(instr.result());
    u32 width = size_of_type(ty);
    assert(width == 8 || width == 16 || width == 32 || width == 64);
    u32 needed_align = 1;
    switch (width) {
    case 16: needed_align = 2; break;
    case 32: needed_align = 4; break;
    case 64: needed_align = 8; break;
    }

    const auto order = static_cast<AtomicOrdering>(instr.op(1).content());
    using EncodeFnTy = bool (Derived::*)(GenericValuePart &&, ValuePart &&);
    EncodeFnTy encode_fn = nullptr;
    if (order == AtomicOrdering::Monotonic) {
      switch (width) {
      case 8: encode_fn = &Derived::encode_atomic_load_u8_mono; break;
      case 16: encode_fn = &Derived::encode_atomic_load_u16_mono; break;
      case 32: encode_fn = &Derived::encode_atomic_load_u32_mono; break;
      case 64: encode_fn = &Derived::encode_atomic_load_u64_mono; break;
      default: TPDE_UNREACHABLE("invalid size");
      }
    } else if (order == AtomicOrdering::Acquire) {
      switch (width) {
      case 8: encode_fn = &Derived::encode_atomic_load_u8_acq; break;
      case 16: encode_fn = &Derived::encode_atomic_load_u16_acq; break;
      case 32: encode_fn = &Derived::encode_atomic_load_u32_acq; break;
      case 64: encode_fn = &Derived::encode_atomic_load_u64_acq; break;
      default: TPDE_UNREACHABLE("invalid size");
      }
    } else {
      assert(order == AtomicOrdering::SequentiallyConsistent);
      switch (width) {
      case 8: encode_fn = &Derived::encode_atomic_load_u8_seqcst; break;
      case 16: encode_fn = &Derived::encode_atomic_load_u16_seqcst; break;
      case 32: encode_fn = &Derived::encode_atomic_load_u32_seqcst; break;
      case 64: encode_fn = &Derived::encode_atomic_load_u64_seqcst; break;
      default: TPDE_UNREACHABLE("invalid size");
      }
    }

    ValueRef res = this->result_ref(instr.result());
    (derived()->*encode_fn)(std::move(addr), res.part(0));
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_call(RustAdaptor::IRInstRef instr, const ValInfo &, u64) {
    auto cb = derived()->create_call_builder();
    if (!cb) {
      return false;
    }

    const IR::Instr calli = this->adaptor->get_instruction(instr);
    const auto func = calli.op(0);
    size_t arg_start = 1;
    bool is_dynamic_function;
    if (func.is_func()) {
      is_dynamic_function = false;
    } else if (func.is_val() || func.is_phi()) {
      is_dynamic_function = true;
    } else {
      assert(false);
    }
    if (is_dynamic_function) {
      arg_start += 1;
    }

    const auto infos = Adaptor::view(is_dynamic_function ?
      this->adaptor->get_callee_infos()[calli.op(arg_start - 1).content()].info
      : this->adaptor->get_functions()[func.content()].args);
    const size_t num_args = calli.num_ops() - arg_start;
    assert(infos.size() <= num_args);
    const bool is_vararg = num_args > infos.size();
    {
      for (size_t i = 0; i < num_args; ++i) {
        const IR::Operand op = calli.op(arg_start + i);
        ArgInfo info = i < infos.size() ? infos[i] : ArgInfo{};

        using CallArg = typename Derived::CallArg;
        CallArg arg{op};

        Type ty = this->adaptor->type_of_ref(op);

        switch (ty) {
          case Type::Bool:
          case Type::i8:
          case Type::i16:
          case Type::i32:
          case Type::i64:
            if (info.extension == ArgExtension::zExt) {
              arg.flag = CallArg::Flag::zext;
              arg.ext_bits = size_of_type(ty);
            } else if (info.extension == ArgExtension::sExt) {
              arg.flag = CallArg::Flag::sext;
              arg.ext_bits = size_of_type(ty);
            }
            break;
          case Type::i128:
            arg.byval_align = 16;
            break;
          case Type::ptr: {
            if (info.kind == ArgKind::ByVal) {
              arg.flag = CallArg::Flag::byval;
              arg.byval_size = info.size;
              arg.byval_align = info.align;
            } else if (info.kind == ArgKind::sRet) {
              arg.flag = CallArg::Flag::sret;
            }
            break;
          }
          default:
            if (is_vector(ty)) {
              arg.byval_align = 16;
            }
            break;
        }

        cb->add_arg(arg);
      }
    }
    {
      if (!is_dynamic_function) {
        SymRef sym = this->ir_func_syms[func.content()];
        cb->call(sym);
      } else {
        auto [_, tgt_vp] = this->val_ref_single(func);
        cb->call(std::move(tgt_vp));
      }
    }

    if (calli.has_result()) {
      tpde::CCAssignment cca;

      const auto res_to_ret = [this, &cb, &cca](IRValueRef res) {
        assert(res.is_val());

        size_t count = this->adaptor->val_parts(res).count();
        ValueRef ref = this->result_ref(res);
        for (size_t i = 0; i < count; ++i) {
          ValuePart part = ref.part(i);
          cb->add_ret(part, cca);
        }
      };

      res_to_ret(calli.result());

      // Invokes reuse this function and may be the last instruction of their block. An AddRet is never the first
      // instruction of a block, so it is enough to stay within the instructions of the function.
      if (instr + 1 < this->adaptor->get_instructions().size()) {
        const IR::Instr pot_addret = this->adaptor->get_instruction(instr + 1);
        if (pot_addret.kind() == InstructionKind::AddRet) {
          res_to_ret(pot_addret.result());
        }
      }
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_invoke(RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);


    // we need to spill here since the call might branch off
    // TODO: this will also spill the call arguments even if the call kills them
    // however, spillBeforeCall already does this anyways so probably something
    // for later
    auto spilled = this->spill_before_branch();

    const auto off_before_call = this->text_writer.offset();
    // compile the call
    // TODO: in the case of an exception we need to invalidate the result
    // registers
    // TODO: if the call needs stack space, this must be undone in the unwind
    // block! LLVM emits .cfi_escape 0x2e, <off>, we should do the same?
    // (Current workaround by treating invoke as dynamic alloca.)
    if (!this->compile_call(inst_ref, val_info, 0)) {
      return false;
    }
    const auto off_after_call = this->text_writer.offset();

    // build the eh table
    IRBlockRef normal_block_ref = cur_succs()[0];
    IRBlockRef unwind_block_ref = cur_succs()[1];
    const bool unwind_block_has_phi = this->adaptor->get_basic_block(unwind_block_ref).phi_len != 0;

    const BasicBlock& normal_block = this->adaptor->get_basic_block(normal_block_ref);
    auto unwind_label =
        this->block_labels[(u32)this->analyzer.block_idx(unwind_block_ref)];

    // We always spill the call result. Also, generate_call might move values
    // again into registers, which we need to release again.
    // TODO: evaluate when exactly this is required.
    spilled |= this->spill_before_branch(/*force_spill=*/true);

    // if the unwind block has phi-nodes, we need more code to propagate values
    // to it so do the propagation logic
    if (unwind_block_has_phi) {
      // generate the jump to the normal successor but don't allow
      // fall-through
      derived()->generate_branch_to_block(Derived::Jump::jmp,
                                          normal_block_ref,
                                          /* split */ false,
                                          /* last_inst */ false);

      this->release_spilled_regs(spilled);

      unwind_label = this->text_writer.label_create();
      this->label_place(unwind_label);

      // allocate the special registers that are set by the unwinding logic
      // so the phi-propagation does not use them as temporaries
      ScratchReg scratch1{derived()}, scratch2{derived()};
      assert(!this->register_file.is_used(Derived::LANDING_PAD_RES_REGS[0]));
      assert(!this->register_file.is_used(Derived::LANDING_PAD_RES_REGS[1]));
      scratch1.alloc_specific(Derived::LANDING_PAD_RES_REGS[0]);
      scratch2.alloc_specific(Derived::LANDING_PAD_RES_REGS[1]);

      derived()->generate_branch_to_block(Derived::Jump::jmp,
                                          unwind_block_ref,
                                          /* split */ false,
                                          /* last_inst */ false);
    } else {
      // allow fall-through
      derived()->generate_branch_to_block(Derived::Jump::jmp,
                                          normal_block_ref,
                                          /* split */ false,
                                          /* last_inst */ true);

      this->release_spilled_regs(spilled);
    }

    const IR::Instr lp = this->adaptor->get_instruction(this->adaptor->get_basic_block(unwind_block_ref).insts_start);
    assert(lp.is(InstructionKind::LandingPad));
    const auto kind = static_cast<LandingPadKind>(lp.op(0).content());

    this->text_writer.except_add_call_site(off_before_call,
                                           off_after_call - off_before_call,
                                           unwind_label,
                                           kind == LandingPadKind::Cleanup);

    switch (kind) {
      case LandingPadKind::Cleanup:
        // no clause so we are done
        break;
      case LandingPadKind::Filter:
        this->text_writer.except_add_empty_spec_action(true);
        break;
      case LandingPadKind::CatchAll:
        this->text_writer.except_add_action(true, SymRef{});
        break;
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_landing_pad(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr lp = this->adaptor->get_instruction(inst_ref);
    const IR::Instr lp_next = this->adaptor->get_instruction(inst_ref + 1);
    this->result_ref(lp.result()).part(0).set_value_reg(Derived::LANDING_PAD_RES_REGS[0]);
    this->result_ref(lp_next.result()).part(0).set_value_reg(Derived::LANDING_PAD_RES_REGS[1]);

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_resume(RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    IRValueRef arg = inst.op(0);

    const auto sym = get_libfunc_sym(LibFunc::resume);

    derived()->create_helper_call({&arg, 1}, nullptr, sym);
    return derived()->compile_unreachable(0, val_info, 0);
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_cast(RustAdaptor::IRInstRef instr, const ValInfo &val_info,
                                                                u64) {
    const IR::Instr casti = this->adaptor->get_instruction(instr);
    assert(casti.result().is_val());

    const auto src = casti.op(0);
    ValueRef src_ref = this->val_ref(src);
    ValueRef res_ref = this->result_ref(casti.result());

    const auto src_part_count = this->adaptor->val_parts(src).count();
    const auto dst_part_count = this->adaptor->val_parts(val_info).count();
    // bitcast only support scalar and vector types of the same size. Multi-part
    // values must be of homogeneous element type.
    if (src_part_count == dst_part_count) {
      for (u32 i = 0; i != dst_part_count; ++i) {
        ValuePartRef res_vpr = res_ref.part(i);
        ValuePartRef src_vpr = src_ref.part(i);
        if (src_vpr.bank() == res_vpr.bank()) {
          assert(src_vpr.part_size() == res_vpr.part_size());
          res_vpr.set_value(std::move(src_vpr));
        } else {
          const u32 size = std::max(src_vpr.part_size(), res_vpr.part_size());
          AsmReg src_reg = src_vpr.load_to_reg();
          derived()->mov(res_vpr.alloc_reg(), src_reg, size);
        }
      }
      return true;
    }

    // In-memory bitcast.
    this->allocate_spill_slot(tpde::AssignmentPartRef{res_ref.assignment(), 0});
    for (u32 i = 0; i != dst_part_count; ++i) {
      tpde::AssignmentPartRef ap{res_ref.assignment(), i};
      ap.set_stack_valid();
    }

    i32 frame_off = tpde::AssignmentPartRef{res_ref.assignment(), 0}.frame_off();
    for (u32 i = 0, n = src_part_count; i != n; ++i) {
      ValuePartRef src_vpr = src_ref.part(i);
      u32 part_size = src_vpr.part_size();
      derived()->spill_reg(src_vpr.load_to_reg(), frame_off, part_size);
      frame_off += part_size;
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_int_ext(RustAdaptor::IRInstRef instr, const ValInfo &,
                                                                   u64 sign) {
    const IR::Instr exti = this->adaptor->get_instruction(instr);
    const Type dst_ty = this->adaptor->type_of_ref(exti.result());
    if (is_vector(dst_ty)) {
      return compile_vector_conv(exti);
    }

    if (!is_integer(dst_ty))
      return false;

    auto src_val = exti.op(0);
    const Type src_ty = this->adaptor->type_of_ref(src_val);

    unsigned src_width = size_of_type(src_ty);
    unsigned dst_width = size_of_type(dst_ty);
    assert(dst_width > src_width);

    auto src_ref = this->val_ref(src_val);
    auto res = this->result_ref(exti.result());

    if (src_width <= 64) {
      ValuePartRef low = src_ref.part(0);
      if (src_width < 64) {
        unsigned ext_width = dst_width <= 64 ? dst_width : 64;
        low = std::move(low).into_extended(sign, src_width, ext_width);
      }
      if (dst_width > 64) {
        auto res_ref_high = res.part(1);

        if (sign) {
          if (!low.has_reg()) {
            low.load_to_reg();
          }
          derived()->encode_fill_with_sign64(low.get_unowned_ref(), res_ref_high);
        } else {
          res_ref_high.set_value(ValuePart{u64{0}, 8, res_ref_high.bank()});
        }
      }

      res.part(0).set_value(std::move(low));
      return true;
    }

    if (src_width < 128 && dst_width <= 128) {
      res.part(0).set_value(src_ref.part(0));
      res.part(1).set_value(
        src_ref.part(1).into_extended(sign, src_width - 64, 64));
      return true;
    }

    return false;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_int_trunc(RustAdaptor::IRInstRef inst, const ValInfo &val_info, u64) {
    const IR::Instr trunci = this->adaptor->get_instruction(inst);
    if (is_vector(val_info.type)) {
      return compile_vector_conv(trunci);
    }
    auto val = trunci.op(0);

    ValueRef src_vr = this->val_ref(val);
    ValueRef res_vr = this->result_ref(trunci.result());

    switch (val_info.type) {
      using enum Type;
      case Bool:
      case i8:
      case i16:
      case i32:
      case i64:
        // no-op, users will extend anyways. When truncating an i128, the first part
        // contains the lowest bits.
        res_vr.part(0).set_value(src_vr.part(0));
        return true;
      case i128:
        res_vr.part(0).set_value(src_vr.part(0));
        res_vr.part(1).set_value(src_vr.part(1));
        return true;
      default:
        TPDE_FATAL("Invalid type for trunc");
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::
  compile_float_ext_trunc(RustAdaptor::IRInstRef instref, const ValInfo &val_info, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(instref);
    if (is_vector(val_info.type)) {
      return compile_vector_conv(inst);
    }

    auto src_val = inst.op(0);
    const Type src_ty = this->adaptor->type_of_ref(src_val);
    const Type dst_ty = this->adaptor->type_of_ref(inst.result());

    auto res_vr = this->result_ref(inst.result());

    if (src_ty == Type::f64 && dst_ty == Type::f32) {
      auto src_ref = this->val_ref(src_val);
      derived()->encode_f64tof32(src_ref.part(0), res_vr.part(0));
    } else if (src_ty == Type::f32 && dst_ty == Type::f64) {
      auto src_ref = this->val_ref(src_val);
      derived()->encode_f32tof64(src_ref.part(0), res_vr.part(0));
    } else {
      return false;
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_float_to_int(RustAdaptor::IRInstRef instref, const ValInfo &val_info, u64 flags) {
    const IR::Instr inst = this->adaptor->get_instruction(instref);
    if (is_vector(val_info.type)) {
      return compile_vector_conv(inst);
    }

    bool sign = flags & 0b01;
    bool saturate = flags & 0b10;

    auto src_val = inst.op(0);
    const Type src_ty = this->adaptor->type_of_ref(src_val);
    const Type dst_ty = this->adaptor->type_of_ref(inst.result());

    const auto bit_width = size_of_type(dst_ty);

    unsigned ty_idx;
    switch (src_ty) {
      using enum Type;
      case f32: ty_idx = 0; break;
      case f64: ty_idx = 1; break;
      default: return false;
    }

    if (dst_ty == Type::i128) {
      if (!saturate) {
        static constexpr auto encode_fns = []() consteval {
          std::array<LibFunc[2], 2> res;
          res[0][0] = LibFunc::fixunssfti;
          res[0][1] = LibFunc::fixsfti;
          res[1][0] = LibFunc::fixunsdfti;
          res[1][1] = LibFunc::fixdfti;
          return res;
        }();
        auto res_ref = this->result_ref(inst.result());

        std::array<IRValueRef, 1> args{src_val};
        LibFunc libfunc = encode_fns[ty_idx][sign];
        derived()->create_helper_call(args, &res_ref, get_libfunc_sym(libfunc));
        return true;
      } else {
        ValueRef src_ref = this->val_ref(src_val);

        static constexpr auto libfuncs = []() consteval {
          std::array<LibFunc[2], 2> res; // [is_double][sign]
          res[0][0] = LibFunc::fixunssfti;
          res[0][1] = LibFunc::fixsfti;
          res[1][0] = LibFunc::fixunsdfti;
          res[1][1] = LibFunc::fixdfti;
          return res;
        }();

        auto cb = derived()->create_call_builder();
        if (!cb) {
          return false;
        }

        tpde::CCAssignment cca;
        ValuePartRef src_part = src_ref.part(0);
        if (src_part.has_assignment()) {
          this->spill(src_part.assignment());
        }

        ValuePartRef scratch_lo{this, Config::GP_BANK};
        ValuePartRef scratch_hi{this, Config::GP_BANK};
        cb->add_arg(std::move(src_part), cca);
        cb->call(get_libfunc_sym(libfuncs[ty_idx][sign]));
        cb->add_ret(std::move(scratch_lo), cca);
        cb->add_ret(std::move(scratch_hi), cca);

        using FixFnTy = bool (Derived::*)(
            GenericValuePart &&, GenericValuePart &&, GenericValuePart &&,
            ValuePart &&, ValuePart &&);
        static constexpr auto fix_fns = []() consteval {
          std::array<FixFnTy[2], 2> res; // [is_double][sign]
          res[0][0] = &Derived::encode_f32tou128_sat_fix;
          res[0][1] = &Derived::encode_f32toi128_sat_fix;
          res[1][0] = &Derived::encode_f64tou128_sat_fix;
          res[1][1] = &Derived::encode_f64toi128_sat_fix;
          return res;
        }();
        ValueRef res_ref = this->result_ref(inst.result());
        return (derived()->*fix_fns[ty_idx][sign])(
            std::move(scratch_lo), std::move(scratch_hi),
            src_ref.part(0),
            res_ref.part(0), res_ref.part(1));
      }
    } else {
      using EncodeFnTy = bool (Derived::*)(GenericValuePart &&, ValuePart &&);
      EncodeFnTy fn;
      if (saturate && bit_width < 32) {
        static constexpr auto narrow_fns = []() {
          // narrow_fns[is_double][is_16bit][sign]
          std::array<EncodeFnTy[2][2], 2> fns{};
          fns[0][0][0] = &Derived::encode_f32tou8_sat;
          fns[0][0][1] = &Derived::encode_f32toi8_sat;
          fns[0][1][0] = &Derived::encode_f32tou16_sat;
          fns[0][1][1] = &Derived::encode_f32toi16_sat;
          fns[1][0][0] = &Derived::encode_f64tou8_sat;
          fns[1][0][1] = &Derived::encode_f64toi8_sat;
          fns[1][1][0] = &Derived::encode_f64tou16_sat;
          fns[1][1][1] = &Derived::encode_f64toi16_sat;
          return fns;
        }();
        if (bit_width != 8 && bit_width != 16) {
          return false;
        }
        fn = narrow_fns[ty_idx][bit_width == 16][sign];
      } else {
        static constexpr auto fns = []() {
          // fns[is_double][dst64][sign][sat]
          std::array<EncodeFnTy[2][2][2], 2> fns{};
          fns[0][0][0][0] = &Derived::encode_f32tou32;
          fns[0][0][0][1] = &Derived::encode_f32tou32_sat;
          fns[0][0][1][0] = &Derived::encode_f32toi32;
          fns[0][0][1][1] = &Derived::encode_f32toi32_sat;
          fns[0][1][0][0] = &Derived::encode_f32tou64;
          fns[0][1][0][1] = &Derived::encode_f32tou64_sat;
          fns[0][1][1][0] = &Derived::encode_f32toi64;
          fns[0][1][1][1] = &Derived::encode_f32toi64_sat;
          fns[1][0][0][0] = &Derived::encode_f64tou32;
          fns[1][0][0][1] = &Derived::encode_f64tou32_sat;
          fns[1][0][1][0] = &Derived::encode_f64toi32;
          fns[1][0][1][1] = &Derived::encode_f64toi32_sat;
          fns[1][1][0][0] = &Derived::encode_f64tou64;
          fns[1][1][0][1] = &Derived::encode_f64tou64_sat;
          fns[1][1][1][0] = &Derived::encode_f64toi64;
          fns[1][1][1][1] = &Derived::encode_f64toi64_sat;
          return fns;
        }();
        fn = fns[ty_idx][bit_width > 32][sign][saturate];
      }

      auto src_ref = this->val_ref(src_val);
      auto res_ref = this->result_ref(inst.result());
      return (derived()->*fn)(src_ref.part(0), res_ref.part(0));
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_int_to_float(RustAdaptor::IRInstRef instref, const ValInfo &val_info, u64 sign) {
    const IR::Instr inst = this->adaptor->get_instruction(instref);
    if (is_vector(val_info.type)) {
      return compile_vector_conv(inst);
    }
    const auto src_val = inst.op(0);
    const Type src_ty = this->adaptor->type_of_ref(src_val);
    const Type dst_ty = this->adaptor->type_of_ref(inst.result());

    auto bit_width = size_of_type(src_ty);

    ValueRef res = this->result_ref(inst.result());

    unsigned ty_idx;
    switch (val_info.type) {
      using enum Type;
      case f32: ty_idx = 0; break;
      case f64: ty_idx = 1; break;
      default: return false;
    }

    if (src_ty == Type::i128) {
      static constexpr auto encode_fns = []() consteval {
        std::array<LibFunc[2], 2> res;
        res[0][0] = LibFunc::floattisf;
        res[0][1] = LibFunc::floattidf;
        res[1][0] = LibFunc::floatuntisf;
        res[1][1] = LibFunc::floatuntidf;
        return res;
      }();

      std::array<IRValueRef, 1> args{src_val};
      LibFunc libfunc = encode_fns[!sign][ty_idx];
      derived()->create_helper_call(args, &res, get_libfunc_sym(libfunc));
    } else {
      ValueRef src = this->val_ref(src_val);

      ValuePartRef src_op = src.part(0);
      if (bit_width < 32) {
        unsigned ext = tpde::util::align_up(bit_width, 32);
        src_op = std::move(src_op).into_extended(sign, bit_width, ext);
      }

      using EncodeFnTy = bool (Derived::*)(GenericValuePart &&, ValuePart &&);
      static constexpr auto encode_fns = []() consteval {
        std::array<EncodeFnTy[2][2], 2> res;
        res[0][0][0] = &Derived::encode_i32tof32;
        res[0][0][1] = &Derived::encode_i32tof64;
        res[0][1][0] = &Derived::encode_i64tof32;
        res[0][1][1] = &Derived::encode_i64tof64;
        res[1][0][0] = &Derived::encode_u32tof32;
        res[1][0][1] = &Derived::encode_u32tof64;
        res[1][1][0] = &Derived::encode_u64tof32;
        res[1][1][1] = &Derived::encode_u64tof64;
        return res;
      }();
      EncodeFnTy fn = encode_fns[!sign][bit_width > 32][ty_idx];
      (derived()->*fn)(std::move(src_op), res.part(0));
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_neg(RustAdaptor::IRInstRef instr, const ValInfo &, u64) {
    const IR::Instr negi = this->adaptor->get_instruction(instr);
    const Type type = this->adaptor->type_of_ref(negi.op(0));
    if (is_vector(type)) {
      const bool is_64 = size_of_type(vector_info(type).second) == 64;
      map_elements(negi.result(), [&](u32, ValuePartRef &out, ValuePartRef &&e) {
        is_64 ? derived()->encode_negi64(std::move(e), out) : derived()->encode_negi32(std::move(e), out);
      }, negi.op(0));
      return true;
    }

    ValueRef src = this->val_ref(negi.op(0));
    ValueRef res = this->result_ref(negi.result());

    switch (type) {
      using enum Type;
      case Bool:
      case i8:
      case i16:
      case i32: derived()->encode_negi32(src.part(0), res.part(0));
        break;
      case i64: derived()->encode_negi64(src.part(0), res.part(0));
        break;
      case i128: derived()->encode_negi128(src.part(0), src.part(1), res.part(0), res.part(1));
        break;
      default: return false;
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_fneg(RustAdaptor::IRInstRef inst, const ValInfo & val_info, u64) {
    const IR::Instr fnegi = this->adaptor->get_instruction(inst);
    ValueRef src = this->val_ref(fnegi.op(0));
    ValueRef res = this->result_ref(fnegi.result());
    auto parts = this->adaptor->val_parts(val_info);
    for (u32 i = 0, n = parts.count(); i != n; ++i) {
      switch (parts.type(i)) {
        using enum Type;
        case f32: derived()->encode_fnegf32(src.part(i), res.part(i)); break;
        case f64: derived()->encode_fnegf64(src.part(i), res.part(i)); break;
        case v2f32: derived()->encode_fnegv2f32(src.part(i), res.part(i)); break;
        case v4f32: derived()->encode_fnegv4f32(src.part(i), res.part(i)); break;
        case v2f64: derived()->encode_fnegv2f64(src.part(i), res.part(i)); break;
        default: return false;
      }
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_not(RustAdaptor::IRInstRef instr, const ValInfo &, u64) {
    const IR::Instr noti = this->adaptor->get_instruction(instr);
    const Type type = this->adaptor->type_of_ref(noti.op(0));
    if (is_vector(type)) {
      const bool is_64 = size_of_type(vector_info(type).second) == 64;
      auto fn = [&](u32, ValuePartRef &out, ValuePartRef &&e) {
        if (is_64)
          derived()->encode_not64(std::move(e), out);
        else
          derived()->encode_not32(std::move(e), out);
      };
      map_elements(noti.result(), fn, noti.op(0));
      return true;
    }

    ValueRef src = this->val_ref(noti.op(0));
    ValueRef res = this->result_ref(noti.result());

    switch (type) {
      using enum Type;
      case Bool: derived()->encode_notbool(src.part(0), res.part(0));
        break;
      case i8:
      case i16:
      case i32: derived()->encode_not32(src.part(0), res.part(0));
        break;
      case i64: derived()->encode_not64(src.part(0), res.part(0));
        break;
      case i128: derived()->encode_not128(src.part(0), src.part(1), res.part(0), res.part(1));
        break;
      default: return false;
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_fcmp(RustAdaptor::IRInstRef instr, const ValInfo &, u64 op) {
    const IR::Instr fcmpi = this->adaptor->get_instruction(instr);
    const Type vec_ty = this->adaptor->type_of_ref(fcmpi.op(0));
    const Type type = this->adaptor->elem_type_of_ref(fcmpi.op(0));

    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, ValuePart &&);
    EncodeFnTy fn = nullptr;

    switch (type) {
      using enum Type;
      using enum FloatCmpOp::Value;
      case f32:
        switch (op) {
          case OEQ: fn = &Derived::encode_fcmp_oeq_float; break;
          case OGT: fn = &Derived::encode_fcmp_ogt_float; break;
          case OGE: fn = &Derived::encode_fcmp_oge_float; break;
          case OLT: fn = &Derived::encode_fcmp_olt_float; break;
          case OLE: fn = &Derived::encode_fcmp_ole_float; break;
          case ONE: fn = &Derived::encode_fcmp_one_float; break;
          case ORD: fn = &Derived::encode_fcmp_ord_float; break;
          case UEQ: fn = &Derived::encode_fcmp_ueq_float; break;
          case UGT: fn = &Derived::encode_fcmp_ugt_float; break;
          case UGE: fn = &Derived::encode_fcmp_uge_float; break;
          case ULT: fn = &Derived::encode_fcmp_ult_float; break;
          case ULE: fn = &Derived::encode_fcmp_ule_float; break;
          case UNE: fn = &Derived::encode_fcmp_une_float; break;
          case UNO: fn = &Derived::encode_fcmp_uno_float; break;
          default: TPDE_UNREACHABLE("invalid fcmp predicate");
        }
        break;
      case f64:
        switch (op) {
          case OEQ: fn = &Derived::encode_fcmp_oeq_double; break;
          case OGT: fn = &Derived::encode_fcmp_ogt_double; break;
          case OGE: fn = &Derived::encode_fcmp_oge_double; break;
          case OLT: fn = &Derived::encode_fcmp_olt_double; break;
          case OLE: fn = &Derived::encode_fcmp_ole_double; break;
          case ONE: fn = &Derived::encode_fcmp_one_double; break;
          case ORD: fn = &Derived::encode_fcmp_ord_double; break;
          case UEQ: fn = &Derived::encode_fcmp_ueq_double; break;
          case UGT: fn = &Derived::encode_fcmp_ugt_double; break;
          case UGE: fn = &Derived::encode_fcmp_uge_double; break;
          case ULT: fn = &Derived::encode_fcmp_ult_double; break;
          case ULE: fn = &Derived::encode_fcmp_ule_double; break;
          case UNE: fn = &Derived::encode_fcmp_une_double; break;
          case UNO: fn = &Derived::encode_fcmp_uno_double; break;
          default: TPDE_UNREACHABLE("invalid fcmp predicate");
        }
        break;
      default: TPDE_UNREACHABLE("invalid fcmp type");
    }

    if (is_vector(vec_ty)) {
      auto map_fn = [&](u32, ValuePartRef &out, ValuePartRef &&l, ValuePartRef &&r) {
        ValuePartRef cmp{this, Config::GP_BANK};
        (derived()->*fn)(std::move(l), std::move(r), std::move(cmp));
        derived()->encode_negi64(std::move(cmp), out);
      };
      map_elements(fcmpi.result(), map_fn, fcmpi.op(0), fcmpi.op(1));
      return true;
    }

    ValueRef lhs = this->val_ref(fcmpi.op(0));
    ValueRef rhs = this->val_ref(fcmpi.op(1));
    ValueRef res = this->result_ref(fcmpi.result());
    return (derived()->*fn)(lhs.part(0), rhs.part(0), res.part(0));
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_ctpop(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);

    const auto width = size_of_type(this->adaptor->type_of_ref(inst.op(0)));
    if (width == 128) {
      ValueRef val_ref = this->val_ref(inst.op(0));
      auto res_ref = this->result_ref(inst.result());
      ValuePartRef lo_cnt{this, Config::GP_BANK};
      ValuePartRef hi_cnt{this, Config::GP_BANK};
      ValuePartRef lo = val_ref.part(0);
      ValuePartRef hi = val_ref.part(1);
      if (!derived()->encode_ctpopi64(std::move(lo), lo_cnt) ||
          !derived()->encode_ctpopi64(std::move(hi), hi_cnt) ||
          !derived()->encode_addi64(std::move(lo_cnt), std::move(hi_cnt), res_ref.part(0))) {
        return false;
      }
      res_ref.part(1).set_value(ValuePartRef(this, 0, 8, Config::GP_BANK));
      return true;
    }

    ValueRef val_ref = this->val_ref(inst.op(0));
    ValuePartRef op = val_ref.part(0);
    if (width % 32) {
      unsigned tgt_width = tpde::util::align_up(width, 32);
      op = std::move(op).into_extended(/*sign=*/false, width, tgt_width);
    }

    auto [res_vr, res_ref] = this->result_ref_single(inst.result());
    if (width <= 32) {
      derived()->encode_ctpopi32(std::move(op), res_ref);
    } else {
      derived()->encode_ctpopi64(std::move(op), res_ref);
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_bswap(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);

    ValueRef val_ref = this->val_ref(inst.op(0));
    auto res_vr = this->result_ref(inst.result());
    switch (size_of_type(this->adaptor->type_of_ref(inst.op(0)))) {
      case 16: return derived()->encode_bswapi16(val_ref.part(0), res_vr.part(0));
      case 32: return derived()->encode_bswapi32(val_ref.part(0), res_vr.part(0));
      case 64: return derived()->encode_bswapi64(val_ref.part(0), res_vr.part(0));
      case 128:
        return derived()->encode_bswapi128(val_ref.part(0), val_ref.part(1),
                                           res_vr.part(0), res_vr.part(1));
      default: return false;
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_ct_lz_tz(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64 op) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    auto val = inst.op(0);

    u32 width_idx = 0;
    switch (size_of_type(this->adaptor->type_of_ref(val))) {
      case 8: width_idx = 0; break;
      case 16: width_idx = 1; break;
      case 32: width_idx = 2; break;
      case 64: width_idx = 3; break;
      case 128: {
        ValueRef val_ref = this->val_ref(val);
        auto res_ref = this->result_ref(inst.result());
        if (op & 2) {
          return derived()->encode_cttzi128(val_ref.part(0), val_ref.part(1), res_ref.part(0));
        }
        return derived()->encode_ctlzi128(val_ref.part(0), val_ref.part(1), res_ref.part(0));
      }
      default: return false;
    }

    using EncodeFnTy = bool (Derived::*)(GenericValuePart &&, ValuePart &&);
    static constexpr EncodeFnTy encode_fns[4][2][2] = {
#define F(n, op, suffix) &Derived::encode_##op##i##n##suffix
      {{F(8, ctlz, ), F(8, ctlz, _zp)}, {F(8, cttz, ), F(32, cttz, _zp)}},
      {{F(16, ctlz, ), F(16, ctlz, _zp)}, {F(16, cttz, ), F(32, cttz, _zp)}},
      {{F(32, ctlz, ), F(32, ctlz, _zp)}, {F(32, cttz, ), F(32, cttz, _zp)}},
      {{F(64, ctlz, ), F(64, ctlz, _zp)}, {F(64, cttz, ), F(64, cttz, _zp)}},
#undef F
  };
    bool zero_is_poison = (op & 1) == 1;
    bool is_cttz = (op & 2) == 2;
    EncodeFnTy fn = encode_fns[width_idx][is_cttz][zero_is_poison];
    return (derived()->*fn)(this->val_ref(val).part(0),
                            this->result_ref(inst.result()).part(0));
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_tls_addr(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    assert(inst.op(0).is_global());

    auto [res_vr, res_ref] = this->result_ref_single(inst.result());
    // TODO: optimize for other TLS access models
    ScratchReg res = derived()->tls_get_addr(global_symbols[inst.op(0).content()],
                                             tpde::TLSModel::GlobalDynamic);
    res_ref.set_value(std::move(res));
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_rotate(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64 op) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    auto val = inst.op(0);

    if (this->adaptor->type_of_ref(val) == Type::i128) {
      ValueRef src = this->val_ref(val);
      ValueRef amt = this->val_ref(inst.op(1));
      ValueRef res = this->result_ref(inst.result());
      ValuePartRef res_lo = res.part(0);
      ValuePartRef res_hi = res.part(1);
      return (op & 1) ? derived()->encode_rori128(src.part(0), src.part(1), amt.part(0), res_lo, res_hi)
                      : derived()->encode_roli128(src.part(0), src.part(1), amt.part(0), res_lo, res_hi);
    }

    u32 width_idx = 0;
    switch (size_of_type(this->adaptor->type_of_ref(val))) {
      case 8: width_idx = 0; break;
      case 16: width_idx = 1; break;
      case 32: width_idx = 2; break;
      case 64: width_idx = 3; break;
      default: return false;
    }

    using EncodeFnTy = bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, ValuePart &&);
    static constexpr EncodeFnTy encode_fns[4][2] = {
#define F(n) {&Derived::encode_roli##n, &Derived::encode_rori##n}
      F(8), F(16), F(32), F(64),
#undef F
    };
    EncodeFnTy fn = encode_fns[width_idx][op & 1];
    return (derived()->*fn)(this->val_ref(val).part(0),
                            this->val_ref(inst.op(1)).part(0),
                            this->result_ref(inst.result()).part(0));
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_funnel_shift(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64 op) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    auto val = inst.op(0);

    if (this->adaptor->type_of_ref(val) == Type::i128) {
      ValueRef a = this->val_ref(val);
      ValueRef b = this->val_ref(inst.op(1));
      ValueRef amt = this->val_ref(inst.op(2));
      ValueRef res = this->result_ref(inst.result());
      ValuePartRef res_lo = res.part(0);
      ValuePartRef res_hi = res.part(1);
      return (op & 1)
          ? derived()->encode_fshri128(a.part(0), a.part(1), b.part(0), b.part(1), amt.part(0), res_lo, res_hi)
          : derived()->encode_fshli128(a.part(0), a.part(1), b.part(0), b.part(1), amt.part(0), res_lo, res_hi);
    }

    u32 width_idx = 0;
    switch (size_of_type(this->adaptor->type_of_ref(val))) {
      case 8: width_idx = 0; break;
      case 16: width_idx = 1; break;
      case 32: width_idx = 2; break;
      case 64: width_idx = 3; break;
      default: return false;
    }

    using EncodeFnTy = bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, GenericValuePart &&, ValuePart &&);
    static constexpr EncodeFnTy encode_fns[4][2] = {
#define F(n) {&Derived::encode_fshli##n, &Derived::encode_fshri##n}
      F(8), F(16), F(32), F(64),
#undef F
    };
    EncodeFnTy fn = encode_fns[width_idx][op & 1];
    return (derived()->*fn)(this->val_ref(val).part(0),
                            this->val_ref(inst.op(1)).part(0),
                            this->val_ref(inst.op(2)).part(0),
                            this->result_ref(inst.result()).part(0));
  }

  /// Lane `idx` of a constant vector (inline `Const` or `ConstVector`), read from the IR.
  template<typename Adaptor, typename Derived, typename Config>
  u64 RustCompilerBase<Adaptor, Derived, Config>::const_vector_elem(IRValueRef vec, unsigned idx) {
    if (vec.is_const_vector()) {
      const ConstVector &cv = this->adaptor->get_const_vectors()[vec.content()];
      const auto [nelem, elem_ty] = vector_info(cv.ty);
      assert(idx < nelem);
      const u32 elem_bytes = size_of_type(elem_ty) / 8;
      u64 lane = 0;
      std::memcpy(&lane, cv.data.data() + size_t{idx} * elem_bytes, elem_bytes);
      return lane;
    }
    assert(vec.is_const());

    const Const imm = this->adaptor->const_value(vec);
    const auto [nelem, elem_ty] = vector_info(imm.ty);
    assert(idx < nelem);
    const unsigned bits = size_of_type(elem_ty);
    const unsigned bit_off = idx * bits;
    if (bit_off >= 128) {
      // Wider constants are only zero / undef.
      return 0;
    }
    // data2 holds the low 64 bits, data1 the high 64 bits
    u64 word = bit_off < 64 ? imm.data2 : imm.data1;
    word >>= bit_off % 64;
    return bits == 64 ? word : word & ((u64{1} << bits) - 1);
  }

  template<typename Adaptor, typename Derived, typename Config>
  void RustCompilerBase<Adaptor, Derived, Config>::extract_element(
    ValueRef &vec_vr, unsigned idx, Type ty, ValuePart &out) {
    if (!vec_vr.has_assignment()) {
      // Constant.
      const u64 elem = const_vector_elem(vec_vr.state.s.data, idx);
      const u32 size = size_of_type(ty) / 8;
      out.set_value(this, ValuePart{elem, size, reg_bank_of_type(ty)});
      return;
    }

    tpde::ValueAssignment *va = vec_vr.assignment();
    u32 elem_sz = size_of_type(ty) / 8;

    if (elem_sz == va->max_part_size) {
      // Scalarized vector: simply take part idx.
      out.set_value(this, vec_vr.part(idx));
      return;
    }

    // Offset inside whole vector
    u32 vector_off = idx * elem_sz;
    // A vector can consist of multiple, equally sized parts.
    u32 part = vector_off / va->max_part_size;
    u32 off_in_part = vector_off % va->max_part_size;
    assert(part < va->part_count);

    this->spill({va, part});
    GenericValuePart addr = derived()->val_spill_slot({va, part});
    auto &expr = std::get<typename GenericValuePart::Expr>(addr.state);
    expr.disp += off_in_part;

    switch (ty) {
      using enum Type;
      case i8: derived()->encode_loadi8_zext(std::move(addr), out); break;
      case i16: derived()->encode_loadi16_zext(std::move(addr), out); break;
      case i32: derived()->encode_loadi32_zext(std::move(addr), out); break;
      case i64:
      case ptr: derived()->encode_loadi64(std::move(addr), out); break;
      case f32: derived()->encode_loadf32(std::move(addr), out); break;
      case f64: derived()->encode_loadf64(std::move(addr), out); break;
      default: TPDE_UNREACHABLE("unexpected vector element type");
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  void RustCompilerBase<Adaptor, Derived, Config>::insert_element(
    ValueRef &vec_vr, unsigned idx, Type ty, GenericValuePart &&el) {
    tpde::ValueAssignment *va = vec_vr.assignment();
    u32 elem_sz = size_of_type(ty) / 8;

    // Offset inside whole vector
    u32 vector_off = idx * elem_sz;
    // A vector can consist of multiple, equally sized parts.
    u32 part = vector_off / va->max_part_size;
    u32 off_in_part = vector_off % va->max_part_size;
    assert(part < va->part_count);

    tpde::AssignmentPartRef ap{va, part};
    if (ap.register_valid()) {
      this->evict(ap);
    } else if (!ap.stack_valid()) {
      // Value part is uninitialized
      this->allocate_spill_slot(ap);
      ap.set_stack_valid();
    }

    GenericValuePart addr = derived()->val_spill_slot(ap);
    auto &expr = std::get<typename GenericValuePart::Expr>(addr.state);
    expr.disp += off_in_part;

    switch (ty) {
      using enum Type;
      case i8: derived()->encode_storei8(std::move(addr), std::move(el)); break;
      case i16: derived()->encode_storei16(std::move(addr), std::move(el)); break;
      case i32: derived()->encode_storei32(std::move(addr), std::move(el)); break;
      case i64:
      case ptr: derived()->encode_storei64(std::move(addr), std::move(el)); break;
      case f32: derived()->encode_storef32(std::move(addr), std::move(el)); break;
      case f64: derived()->encode_storef64(std::move(addr), std::move(el)); break;
      default: TPDE_UNREACHABLE("unexpected vector element type");
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_extract_element(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    // operands: vec, index
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const IRValueRef src = inst.op(0);
    const IRValueRef index = inst.op(1);

    ValueRef vec_vr = this->val_ref(src);
    auto [res_vr, result] = this->result_ref_single(inst.result());

    const unsigned nelem = vector_info(this->adaptor->type_of_ref(src)).first;
    const Type bvt = val_info.type;

    if (index.is_const()) {
      unsigned cidx = this->adaptor->const_value(index).data2;
      cidx = cidx < nelem ? cidx : 0;
      derived()->extract_element(vec_vr, cidx, bvt, result);
      return true;
    }

    if (!vec_vr.has_assignment()) {
      // TODO: support dynamic extractelement from constant vectors.
      return false;
    }

    // First, copy value into the spill slot.
    for (unsigned i = 0; i < vec_vr.assignment()->part_count; ++i) {
      this->spill(tpde::AssignmentPartRef{vec_vr.assignment(), i});
    }

    // Second, create address. Mask index, out-of-bounds access are just poison.
    ValuePartRef idx_scratch{this, Config::GP_BANK};
    GenericValuePart addr = derived()->val_spill_slot({vec_vr.assignment(), 0});
    auto &expr = std::get<typename GenericValuePart::Expr>(addr.state);
    derived()->encode_landi64(this->val_ref(index).part(0),
                              ValuePartRef{this, u64{nelem - 1}, 8, Config::GP_BANK},
                              idx_scratch);
    assert(expr.scale == 0);
    expr.scale = size_of_type(bvt) / 8;
    expr.index = std::move(idx_scratch).into_scratch();

    // Third, do the load.
    switch (bvt) {
      using enum Type;
      case i8: derived()->encode_loadi8_zext(std::move(addr), result); break;
      case i16: derived()->encode_loadi16_zext(std::move(addr), result); break;
      case i32: derived()->encode_loadi32_zext(std::move(addr), result); break;
      case i64:
      case ptr: derived()->encode_loadi64(std::move(addr), result); break;
      case f32: derived()->encode_loadf32(std::move(addr), result); break;
      case f64: derived()->encode_loadf64(std::move(addr), result); break;
      default: TPDE_UNREACHABLE("unexpected vector element type");
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_insert_element(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    // operands: vec, index, elem
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const IRValueRef index = inst.op(1);

    const auto [nelem, bvt] = vector_info(val_info.type);

    auto [val_ref, val] = this->val_ref_single(inst.op(2));
    ValueRef res_vr{derived()};

    // We do the dynamic insert in the spill slot of result.
    // First, copy value into the result. We must also do this for constant
    // indices, because the value reference must always be initialized.
    {
      ValueRef src_vr = this->val_ref(inst.op(0));
      if (src_vr.is_owned()) {
        res_vr = this->result_ref_alias(inst.result(), std::move(src_vr));
      } else {
        res_vr = this->result_ref(inst.result());
        for (u32 i = 0; i < res_vr.assignment()->part_count; ++i) {
          res_vr.part(i).set_value(src_vr.part(i));
        }
      }
    }

    if (index.is_const()) {
      unsigned cidx = this->adaptor->const_value(index).data2;
      cidx = cidx < nelem ? cidx : 0;
      derived()->insert_element(res_vr, cidx, bvt, std::move(val));
      // No need for ref counting: all operands and results were ValuePartRefs.
      return true;
    }

    // Evict, because we will overwrite the value in the stack slot.
    for (unsigned i = 0; i < res_vr.assignment()->part_count; ++i) {
      tpde::AssignmentPartRef ap{res_vr.assignment(), i};
      if (ap.register_valid()) {
        this->evict(ap);
      }
    }

    // Second, create address. Mask index, out-of-bounds access are just poison.
    ValuePartRef idx_scratch{this, Config::GP_BANK};
    GenericValuePart addr = derived()->val_spill_slot({res_vr.assignment(), 0});
    auto &expr = std::get<typename GenericValuePart::Expr>(addr.state);
    derived()->encode_landi64(this->val_ref(index).part(0),
                              ValuePartRef{this, u64{nelem - 1}, 8, Config::GP_BANK},
                              idx_scratch);
    assert(expr.scale == 0);
    expr.scale = val.part_size();
    expr.index = std::move(idx_scratch).into_scratch();

    // Third, do the store.
    switch (bvt) {
      using enum Type;
      case i8: derived()->encode_storei8(std::move(addr), std::move(val)); break;
      case i16: derived()->encode_storei16(std::move(addr), std::move(val)); break;
      case i32: derived()->encode_storei32(std::move(addr), std::move(val)); break;
      case i64:
      case ptr: derived()->encode_storei64(std::move(addr), std::move(val)); break;
      case f32: derived()->encode_storef32(std::move(addr), std::move(val)); break;
      case f64: derived()->encode_storef64(std::move(addr), std::move(val)); break;
      default: TPDE_UNREACHABLE("unexpected vector element type");
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_shuffle_vector(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    // operands: lhs, rhs, constant mask vector
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const IRValueRef lhs = inst.op(0);
    const IRValueRef rhs = inst.op(1);

    const auto [dst_nelem, bvt] = vector_info(val_info.type);
    const unsigned src_nelem = vector_info(this->adaptor->type_of_ref(lhs)).first;
    assert(inst.num_ops() == 3);
    const IRValueRef mask_vec = inst.op(2);

    auto bank = reg_bank_of_type(bvt);
    auto size = size_of_type(bvt) / 8;

    ValueRef lhs_vr = this->val_ref(lhs);
    ValueRef rhs_vr = this->val_ref(rhs);
    ValueRef res_vr = this->result_ref(inst.result());

    ValuePartRef tmp{this, bank};
    for (unsigned i = 0; i < dst_nelem; i++) {
      const unsigned mask = const_vector_elem(mask_vec, i);
      const bool src_is_lhs = mask < src_nelem;
      const IRValueRef src = src_is_lhs ? lhs : rhs;
      if (src.is_const() || src.is_const_vector()) {
        const u64 const_elem = const_vector_elem(src, mask % src_nelem);
        ValuePartRef const_ref{this, const_elem, size, bank};
        derived()->insert_element(res_vr, i, bvt, std::move(const_ref));
      } else {
        ValueRef src_vr = (src_is_lhs ? lhs_vr : rhs_vr).disowned();
        derived()->extract_element(src_vr, mask % src_nelem, bvt, tmp);
        derived()->insert_element(res_vr, i, bvt, std::move(tmp));
      }
    }

    // Make sure that all parts are initialized.
    for (u32 i = 0, n = res_vr.assignment()->part_count; i != n; ++i) {
      tpde::AssignmentPartRef ap{res_vr.assignment(), i};
      if (!ap.register_valid() && !ap.stack_valid()) {
        // Value part is uninitialized
        this->allocate_spill_slot(ap);
        ap.set_stack_valid();
      }
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_icmp_vector(IR::Instr inst) {
    // Unlike LLVM, the result is not an i1 vector but a mask vector with the
    // same type as the operands (all bits of a lane set if true), as required
    // by the Rust simd comparison intrinsics.
    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, ValuePart &&);
    // fns[pred][type]
    static constexpr auto fns = []() constexpr {
      std::array<EncodeFnTy[7], 10> res{};

#define FN_ENTRY(pred, predname, sign)                                          \
    res[pred][0] = &Derived::encode_icmpmask_##predname##v8##sign##8;             \
    res[pred][1] = &Derived::encode_icmpmask_##predname##v4##sign##16;            \
    res[pred][2] = &Derived::encode_icmpmask_##predname##v2##sign##32;            \
    res[pred][3] = &Derived::encode_icmpmask_##predname##v16##sign##8;            \
    res[pred][4] = &Derived::encode_icmpmask_##predname##v8##sign##16;            \
    res[pred][5] = &Derived::encode_icmpmask_##predname##v4##sign##32;            \
    res[pred][6] = &Derived::encode_icmpmask_##predname##v2##sign##64;

      FN_ENTRY(0, eq, u)
      FN_ENTRY(1, ne, u)
      FN_ENTRY(2, ugt, u)
      FN_ENTRY(3, uge, u)
      FN_ENTRY(4, ult, u)
      FN_ENTRY(5, ule, u)
      FN_ENTRY(6, sgt, i)
      FN_ENTRY(7, sge, i)
      FN_ENTRY(8, slt, i)
      FN_ENTRY(9, sle, i)
#undef FN_ENTRY

      return res;
    }();

    unsigned pred_idx;
    switch (inst.kind()) {
      case InstructionKind::CMPeq: pred_idx = 0; break;
      case InstructionKind::CMPne: pred_idx = 1; break;
      case InstructionKind::CMPugt: pred_idx = 2; break;
      case InstructionKind::CMPuge: pred_idx = 3; break;
      case InstructionKind::CMPult: pred_idx = 4; break;
      case InstructionKind::CMPule: pred_idx = 5; break;
      case InstructionKind::CMPsgt: pred_idx = 6; break;
      case InstructionKind::CMPsge: pred_idx = 7; break;
      case InstructionKind::CMPslt: pred_idx = 8; break;
      case InstructionKind::CMPsle: pred_idx = 9; break;
      default: TPDE_UNREACHABLE("invalid icmp predicate");
    }

    // Scalarized vectors: one mask per part. fns[pred][is_64]
    static constexpr auto scalar_fns = []() constexpr {
      std::array<EncodeFnTy[2], 10> res{};
#define FN_ENTRY(pred, predname)                                               \
    res[pred][0] = &Derived::encode_icmpmask_##predname##i32;                    \
    res[pred][1] = &Derived::encode_icmpmask_##predname##i64;
      FN_ENTRY(0, eq)
      FN_ENTRY(1, ne)
      FN_ENTRY(2, ugt)
      FN_ENTRY(3, uge)
      FN_ENTRY(4, ult)
      FN_ENTRY(5, ule)
      FN_ENTRY(6, sgt)
      FN_ENTRY(7, sge)
      FN_ENTRY(8, slt)
      FN_ENTRY(9, sle)
#undef FN_ENTRY
      return res;
    }();
    const bool is_signed = pred_idx >= 6;

    auto lhs_vr = this->val_ref(inst.op(0));
    auto rhs_vr = this->val_ref(inst.op(1));
    auto res = this->result_ref(inst.result());

    // Vectors wider than 128 bit are compared part by part.
    auto parts = this->adaptor->val_parts(this->adaptor->type_of_ref(inst.op(0)));
    for (u32 i = 0, n = parts.count(); i != n; ++i) {
      const Type part_ty = parts.type(i);
      unsigned ty_idx;
      switch (part_ty) {
        using enum Type;
        case v2i8:
        case v4i8:
        case v8i8: ty_idx = 0; break;
        case v2i16:
        case v4i16: ty_idx = 1; break;
        case v2i32: ty_idx = 2; break;
        case v16i8: ty_idx = 3; break;
        case v8i16: ty_idx = 4; break;
        case v4i32: ty_idx = 5; break;
        case v2i64: ty_idx = 6; break;
        case i8:
        case i16:
        case i32:
        case i64: {
          const unsigned bits = size_of_type(part_ty);
          ValuePartRef lhs = lhs_vr.part(i);
          ValuePartRef rhs = rhs_vr.part(i);
          if (bits < 32) {
            lhs = std::move(lhs).into_extended(is_signed, bits, 32);
            rhs = std::move(rhs).into_extended(is_signed, bits, 32);
          }
          (derived()->*scalar_fns[pred_idx][bits == 64])(std::move(lhs), std::move(rhs), res.part(i));
          continue;
        }
        default: return false;
      }
      (derived()->*fns[pred_idx][ty_idx])(lhs_vr.part(i), rhs_vr.part(i), res.part(i));
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_fmuladd(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    ValueRef op1 = this->val_ref(inst.op(0));
    ValueRef op2 = this->val_ref(inst.op(1));
    ValueRef op3 = this->val_ref(inst.op(2));
    ValueRef res = this->result_ref(inst.result());

    using EncodeFnTy = bool (Derived::*)(GenericValuePart &&,
                                         GenericValuePart &&,
                                         GenericValuePart &&,
                                         ValuePart &&);
    EncodeFnTy fn = nullptr;
    switch (val_info.type) {
      using enum Type;
      case f32: fn = &Derived::encode_fmuladdf32; break;
      case f64: fn = &Derived::encode_fmuladdf64; break;
      case v2f32: fn = &Derived::encode_fmuladdv2f32; break;
      case v4f32: fn = &Derived::encode_fmuladdv4f32; break;
      case v2f64: fn = &Derived::encode_fmuladdv2f64; break;
      default: return false;
    }
    return (derived()->*fn)(op1.part(0), op2.part(0), op3.part(0), res.part(0));
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_vector_reduce(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64 op_val) {
    // operands: vec, or vec, start value for the ordered reductions
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const bool has_start_elem = op_val & REDUCE_ORDERED;
    const ReduceOp op = static_cast<ReduceOp::Value>(op_val & ~REDUCE_ORDERED);

    const IRValueRef src_op = inst.op(0);
    const auto [nelem, elem_ty] = vector_info(this->adaptor->type_of_ref(src_op));
    const unsigned bits = size_of_type(elem_ty);
    const bool is_64 = bits == 64;
    const bool float_elem = is_float(elem_ty);

    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, ValuePart &);
    EncodeFnTy fn;
    // Integer min / max need the lanes extended to 32 bit.
    bool ext = false;
    bool ext_sign = false;
    switch (op) {
      case ReduceOp::add:
        if (float_elem) {
          fn = is_64 ? EncodeFnTy{&Derived::encode_addf64} : EncodeFnTy{&Derived::encode_addf32};
        } else {
          fn = is_64 ? EncodeFnTy{&Derived::encode_addi64} : EncodeFnTy{&Derived::encode_addi32};
        }
        break;
      case ReduceOp::mul:
        if (float_elem) {
          fn = is_64 ? EncodeFnTy{&Derived::encode_mulf64} : EncodeFnTy{&Derived::encode_mulf32};
        } else {
          fn = is_64 ? EncodeFnTy{&Derived::encode_muli64} : EncodeFnTy{&Derived::encode_muli32};
        }
        break;
      // Mask lanes are all ones or zero, so any / all are or / and.
      case ReduceOp::all:
      case ReduceOp::land: fn = is_64 ? EncodeFnTy{&Derived::encode_landi64} : EncodeFnTy{&Derived::encode_landi32}; break;
      case ReduceOp::any:
      case ReduceOp::lor: fn = is_64 ? EncodeFnTy{&Derived::encode_lori64} : EncodeFnTy{&Derived::encode_lori32}; break;
      case ReduceOp::lxor: fn = is_64 ? EncodeFnTy{&Derived::encode_lxori64} : EncodeFnTy{&Derived::encode_lxori32}; break;
      case ReduceOp::smin:
        fn = is_64 ? EncodeFnTy{&Derived::encode_smini64} : EncodeFnTy{&Derived::encode_smini32};
        ext = true;
        ext_sign = true;
        break;
      case ReduceOp::umin:
        fn = is_64 ? EncodeFnTy{&Derived::encode_umini64} : EncodeFnTy{&Derived::encode_umini32};
        ext = true;
        break;
      case ReduceOp::smax:
        fn = is_64 ? EncodeFnTy{&Derived::encode_smaxi64} : EncodeFnTy{&Derived::encode_smaxi32};
        ext = true;
        ext_sign = true;
        break;
      case ReduceOp::umax:
        fn = is_64 ? EncodeFnTy{&Derived::encode_umaxi64} : EncodeFnTy{&Derived::encode_umaxi32};
        ext = true;
        break;
      case ReduceOp::fmin: fn = is_64 ? EncodeFnTy{&Derived::encode_minnumf64} : EncodeFnTy{&Derived::encode_minnumf32}; break;
      case ReduceOp::fmax: fn = is_64 ? EncodeFnTy{&Derived::encode_maxnumf64} : EncodeFnTy{&Derived::encode_maxnumf32}; break;
      default: return false;
    }
    ext = ext && bits < 32;

    ValueRef src_ref = this->val_ref(src_op);
    ValueRef src_ref_disowned = src_ref.disowned();

    const tpde::RegBank bank = reg_bank_of_type(elem_ty);
    ValuePartRef elem{this, bank};
    ValuePartRef acc{this, bank};

    if (has_start_elem) {
      acc.set_value(this->val_ref(inst.op(1)).part(0).into_scratch());
    } else {
      derived()->extract_element(src_ref_disowned, 0, elem_ty, acc);
    }
    if (ext) {
      acc = std::move(acc).into_extended(ext_sign, bits, 32);
    }

    for (unsigned i = has_start_elem ? 0 : 1; i != nelem; i++) {
      derived()->extract_element(src_ref_disowned, i, elem_ty, elem);
      if (ext) {
        elem = std::move(elem).into_extended(ext_sign, bits, 32);
      }
      (derived()->*fn)(std::move(acc), std::move(elem), acc);
    }

    this->result_ref(inst.result()).part(0).set_value(std::move(acc));

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  void RustCompilerBase<Adaptor, Derived, Config>::encode_load_elem(
    GenericValuePart &&addr, Type ty, ValuePart &out) {
    switch (ty) {
      using enum Type;
      case Bool:
      case i8: derived()->encode_loadi8_zext(std::move(addr), out); break;
      case i16: derived()->encode_loadi16_zext(std::move(addr), out); break;
      case i32: derived()->encode_loadi32_zext(std::move(addr), out); break;
      case i64:
      case ptr: derived()->encode_loadi64(std::move(addr), out); break;
      case f32: derived()->encode_loadf32(std::move(addr), out); break;
      case f64: derived()->encode_loadf64(std::move(addr), out); break;
      default: TPDE_UNREACHABLE("unexpected vector element type");
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  void RustCompilerBase<Adaptor, Derived, Config>::encode_store_elem(
    GenericValuePart &&addr, Type ty, GenericValuePart &&val) {
    switch (ty) {
      using enum Type;
      case Bool:
      case i8: derived()->encode_storei8(std::move(addr), std::move(val)); break;
      case i16: derived()->encode_storei16(std::move(addr), std::move(val)); break;
      case i32: derived()->encode_storei32(std::move(addr), std::move(val)); break;
      case i64:
      case ptr: derived()->encode_storei64(std::move(addr), std::move(val)); break;
      case f32: derived()->encode_storef32(std::move(addr), std::move(val)); break;
      case f64: derived()->encode_storef64(std::move(addr), std::move(val)); break;
      default: TPDE_UNREACHABLE("unexpected vector element type");
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  typename RustCompilerBase<Adaptor, Derived, Config>::GenericValuePart
  RustCompilerBase<Adaptor, Derived, Config>::elem_stack_addr(
    ValueRef &vec_vr, unsigned idx, u32 elem_sz) {
    // Address of element idx in the spill slot of the vector. The register
    // copy of the part stays valid.
    tpde::ValueAssignment *va = vec_vr.assignment();
    u32 vector_off = idx * elem_sz;
    u32 part = vector_off / va->max_part_size;
    u32 off_in_part = vector_off % va->max_part_size;
    assert(part < va->part_count);

    tpde::AssignmentPartRef ap{va, part};
    if (ap.register_valid()) {
      this->spill(ap);
    } else if (!ap.stack_valid()) {
      this->allocate_spill_slot(ap);
      ap.set_stack_valid();
    }
    GenericValuePart addr = derived()->val_spill_slot(ap);
    std::get<typename GenericValuePart::Expr>(addr.state).disp += off_in_part;
    return addr;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_vector_splat(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    // operands: scalar
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const auto [nelem, elem_ty] = vector_info(val_info.type);
    const u32 size = size_of_type(elem_ty) / 8;
    const tpde::RegBank bank = reg_bank_of_type(elem_ty);

    ValueRef val_vr = this->val_ref(inst.op(0));
    ValuePartRef val = val_vr.part(0);
    ValueRef res = this->result_ref(inst.result());

    // There are no encode functions for splats (encodegen lacks the moves into
    // vector registers), so insert every element.
    if (val.is_const()) {
      const u64 data = val.const_data()[0];
      for (u32 i = 0; i != nelem; ++i) {
        derived()->insert_element(res, i, elem_ty, ValuePartRef{this, data, size, bank});
      }
      return true;
    }

    ValuePartRef tmp = std::move(val).into_temporary();
    for (u32 i = 0; i != nelem; ++i) {
      derived()->insert_element(res, i, elem_ty, tmp.get_unowned_ref());
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_vector_conv(IR::Instr inst) {
    // Element-wise integer / float conversion of vectors with the same length.
    const Type src_ty = this->adaptor->type_of_ref(inst.op(0));
    const Type dst_ty = this->adaptor->type_of_ref(inst.result());
    const auto [nelem, src_elem] = vector_info(src_ty);
    const Type dst_elem = vector_info(dst_ty).second;
    assert(nelem == vector_info(dst_ty).first);
    const unsigned src_bits = size_of_type(src_elem);
    const unsigned dst_bits = size_of_type(dst_elem);

    using EncodeFnTy = bool (Derived::*)(GenericValuePart &&, ValuePart &);
    // float -> int, [src is f64][dst is 64 bit][sign][sat]
    static constexpr auto ftoi_fns = []() {
      std::array<EncodeFnTy[2][2][2], 2> fns{};
      fns[0][0][0][0] = &Derived::encode_f32tou32;
      fns[0][0][0][1] = &Derived::encode_f32tou32_sat;
      fns[0][0][1][0] = &Derived::encode_f32toi32;
      fns[0][0][1][1] = &Derived::encode_f32toi32_sat;
      fns[0][1][0][0] = &Derived::encode_f32tou64;
      fns[0][1][0][1] = &Derived::encode_f32tou64_sat;
      fns[0][1][1][0] = &Derived::encode_f32toi64;
      fns[0][1][1][1] = &Derived::encode_f32toi64_sat;
      fns[1][0][0][0] = &Derived::encode_f64tou32;
      fns[1][0][0][1] = &Derived::encode_f64tou32_sat;
      fns[1][0][1][0] = &Derived::encode_f64toi32;
      fns[1][0][1][1] = &Derived::encode_f64toi32_sat;
      fns[1][1][0][0] = &Derived::encode_f64tou64;
      fns[1][1][0][1] = &Derived::encode_f64tou64_sat;
      fns[1][1][1][0] = &Derived::encode_f64toi64;
      fns[1][1][1][1] = &Derived::encode_f64toi64_sat;
      return fns;
    }();
    // int -> float, [unsigned][src is 64 bit][dst is f64]
    static constexpr auto itof_fns = []() {
      std::array<EncodeFnTy[2][2], 2> fns{};
      fns[0][0][0] = &Derived::encode_i32tof32;
      fns[0][0][1] = &Derived::encode_i32tof64;
      fns[0][1][0] = &Derived::encode_i64tof32;
      fns[0][1][1] = &Derived::encode_i64tof64;
      fns[1][0][0] = &Derived::encode_u32tof32;
      fns[1][0][1] = &Derived::encode_u32tof64;
      fns[1][1][0] = &Derived::encode_u64tof32;
      fns[1][1][1] = &Derived::encode_u64tof64;
      return fns;
    }();

    const tpde::RegBank dst_bank = reg_bank_of_type(dst_elem);
    map_elements(inst.result(), [&](u32, ValuePartRef &out, ValuePartRef &&elem) {
      switch (inst.kind()) {
        case InstructionKind::zExt:
        case InstructionKind::sExt:
          out = std::move(elem).into_extended(inst.kind() == InstructionKind::sExt, src_bits, dst_bits);
          break;
        case InstructionKind::Trunc:
          // Only the low bits get stored by insert_element.
          out = std::move(elem);
          break;
        case InstructionKind::fExt:
          derived()->encode_f32tof64(std::move(elem), out);
          break;
        case InstructionKind::fTrunc:
          derived()->encode_f64tof32(std::move(elem), out);
          break;
        case InstructionKind::sTof:
        case InstructionKind::uTof: {
          const bool sign = inst.kind() == InstructionKind::sTof;
          if (src_bits < 32) {
            elem = std::move(elem).into_extended(sign, src_bits, 32);
          }
          (derived()->*itof_fns[!sign][src_bits > 32][dst_elem == Type::f64])(std::move(elem), out);
          break;
        }
        case InstructionKind::fTos:
        case InstructionKind::fTou:
        case InstructionKind::fTos_sat:
        case InstructionKind::fTou_sat: {
          const bool sign = inst.kind() == InstructionKind::fTos || inst.kind() == InstructionKind::fTos_sat;
          const bool sat = inst.kind() == InstructionKind::fTos_sat || inst.kind() == InstructionKind::fTou_sat;
          const bool src_64 = src_elem == Type::f64;
          if (dst_bits >= 32) {
            (derived()->*ftoi_fns[src_64][dst_bits > 32][sign][sat])(std::move(elem), out);
            break;
          }
          // Narrow results: convert to i32 (in range for all narrow types) and
          // clamp if saturating.
          (derived()->*ftoi_fns[src_64][0][1][sat])(std::move(elem), out);
          if (sat) {
            const i64 lo = sign ? -(i64{1} << (dst_bits - 1)) : 0;
            const i64 hi = sign ? (i64{1} << (dst_bits - 1)) - 1 : (i64{1} << dst_bits) - 1;
            ValuePartRef clamped{this, dst_bank};
            derived()->encode_smini32(std::move(out), ValuePartRef{this, u64(hi) & 0xffff'ffff, 4, dst_bank}, clamped);
            derived()->encode_smaxi32(std::move(clamped), ValuePartRef{this, u64(lo) & 0xffff'ffff, 4, dst_bank}, out);
          }
          break;
        }
        default: TPDE_UNREACHABLE("invalid vector conversion");
      }
    }, inst.op(0));
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_select_bitmask(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    // operands: integer bitmask, then, else; lane i is selected by bit i
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const Type elem_ty = vector_info(val_info.type).second;

    ValueRef mask_vr = this->val_ref(inst.op(0));
    ValuePartRef mask = mask_vr.part(0);
    const bool mask_const = mask.is_const();
    const u64 mask_data = mask_const ? mask.const_data()[0] : 0;
    if (!mask_const) {
      mask = std::move(mask).into_temporary();
    }

    const auto fn = select_fn(elem_ty);

    map_elements(inst.result(), [&](u32 i, ValuePartRef &out, ValuePartRef &&l, ValuePartRef &&r) {
      // The select only looks at the lowest bit of the condition.
      ValuePartRef cond{this, Config::GP_BANK};
      if (mask_const) {
        cond = ValuePartRef{this, (mask_data >> i) & 1, 1, Config::GP_BANK};
      } else {
        derived()->encode_shri64(mask.get_unowned_ref(),
                                 ValuePartRef{this, u64{i}, 8, Config::GP_BANK},
                                 cond);
      }
      (derived()->*fn)(std::move(cond), std::move(l), std::move(r), out);
    }, inst.op(1), inst.op(2));
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_vector_bitmask(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    // operands: mask vector; bit i of the result is the top bit of lane i
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const Type src_ty = this->adaptor->type_of_ref(inst.op(0));
    if (vector_info(src_ty).first > 64) {
      return false;
    }

    ValueRef src_vr = this->val_ref(inst.op(0));
    ValuePartRef acc{this, Config::GP_BANK};
    acc.set_value(ValuePartRef{this, u64{0}, 8, Config::GP_BANK}.into_scratch());

    auto parts = this->adaptor->val_parts(src_ty);
    u32 lane = 0;
    for (u32 i = 0, n = parts.count(); i != n; ++i) {
      const Type part_ty = parts.type(i);
      const u32 lanes = is_vector(part_ty) ? vector_info(part_ty).first : 1;

      // Mask lanes are all ones or zero, so the lowest bit is the top bit. The
      // upper result bits of the truncation are undefined and get cut off.
      ValuePartRef part_mask{this, Config::GP_BANK};
      switch (part_ty) {
        using enum Type;
        case v2i8:
        case v4i8:
        case v8i8: derived()->encode_trunc_v8i8_1(src_vr.part(i), part_mask); break;
        case v2i16:
        case v4i16: derived()->encode_trunc_v4i16_1(src_vr.part(i), part_mask); break;
        case v2i32: derived()->encode_trunc_v2i32_1(src_vr.part(i), part_mask); break;
        case v16i8: derived()->encode_trunc_v16i8_1(src_vr.part(i), part_mask); break;
        case v8i16: derived()->encode_trunc_v8i16_1(src_vr.part(i), part_mask); break;
        case v4i32: derived()->encode_trunc_v4i32_1(src_vr.part(i), part_mask); break;
        case v2i64: derived()->encode_trunc_v2i64_1(src_vr.part(i), part_mask); break;
        case i8:
        case i16:
        case i32:
        case i64: part_mask = src_vr.part(i); break;
        default: return false;
      }
      ValuePartRef trimmed{this, Config::GP_BANK};
      derived()->encode_landi64(std::move(part_mask),
                                ValuePartRef{this, (u64{1} << lanes) - 1, 8, Config::GP_BANK},
                                trimmed);
      part_mask = std::move(trimmed);
      if (lane != 0) {
        ValuePartRef shifted{this, Config::GP_BANK};
        derived()->encode_shli64(std::move(part_mask),
                                 ValuePartRef{this, u64{lane}, 8, Config::GP_BANK},
                                 shifted);
        part_mask = std::move(shifted);
      }
      derived()->encode_lori64(std::move(acc), std::move(part_mask), acc);
      lane += lanes;
    }

    this->result_ref(inst.result()).part(0).set_value(std::move(acc));
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_masked_mem(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64 op_val) {
    // operands:
    //   gather: default, pointers, mask, align
    //   scatter: values, pointers, mask, align
    //   masked load: mask, pointer, default, align
    //   masked store: mask, pointer, values, align
    //
    // Done element-wise without branches: disabled lanes access the element of
    // the vector in its own spill slot instead (loading the default value or
    // storing the value to where it already is).
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const MaskedMemOp op = static_cast<MaskedMemOp::Value>(op_val);
    const bool is_load = op == MaskedMemOp::gather || op == MaskedMemOp::load;
    const bool lane_ptrs = op == MaskedMemOp::gather || op == MaskedMemOp::scatter;

    const IRValueRef vals = lane_ptrs ? inst.op(0) : inst.op(2);
    const IRValueRef mask = lane_ptrs ? inst.op(2) : inst.op(0);
    const auto [nelem, elem_ty] = vector_info(this->adaptor->type_of_ref(vals));
    const Type mask_elem = vector_info(this->adaptor->type_of_ref(mask)).second;
    const u32 elem_sz = size_of_type(elem_ty) / 8;
    const tpde::RegBank bank = reg_bank_of_type(elem_ty);

    ValueRef mask_vr = this->val_ref(mask);
    ValueRef ptr_vr = this->val_ref(inst.op(1));
    ValuePartRef base{this};
    if (!lane_ptrs) {
      base = ptr_vr.part(0).into_temporary();
    }

    ValueRef vec_vr{derived()};
    if (is_load) {
      // Start with the default values in the result.
      ValueRef src_vr = this->val_ref(vals);
      if (src_vr.is_owned()) {
        vec_vr = this->result_ref_alias(inst.result(), std::move(src_vr));
      } else {
        vec_vr = this->result_ref(inst.result());
        for (u32 i = 0; i < vec_vr.assignment()->part_count; ++i) {
          vec_vr.part(i).set_value(src_vr.part(i));
        }
      }
    } else {
      vec_vr = this->val_ref(vals);
      if (!vec_vr.has_assignment()) {
        // Constant values have no spill slot to redirect disabled lanes to.
        return false;
      }
    }

    for (u32 i = 0; i != nelem; ++i) {
      ValuePartRef lane_mask{this, Config::GP_BANK};
      ValueRef mask_unowned = mask_vr.disowned();
      derived()->extract_element(mask_unowned, i, mask_elem, lane_mask);

      ValuePartRef lane_ptr{this, Config::GP_BANK};
      if (lane_ptrs) {
        ValueRef ptr_unowned = ptr_vr.disowned();
        derived()->extract_element(ptr_unowned, i, Type::i64, lane_ptr);
      } else {
        derived()->encode_addi64(base.get_unowned_ref(),
                                 ValuePartRef{this, u64{i * elem_sz}, 8, Config::GP_BANK},
                                 lane_ptr);
      }

      // Mask lanes are all ones or zero, the select only looks at the lowest bit.
      ValuePartRef addr{this, Config::GP_BANK};
      derived()->encode_select_i64(std::move(lane_mask),
                                   std::move(lane_ptr),
                                   elem_stack_addr(vec_vr, i, elem_sz),
                                   addr);

      ValuePartRef elem{this, bank};
      if (is_load) {
        derived()->encode_load_elem(std::move(addr), elem_ty, elem);
        derived()->insert_element(vec_vr, i, elem_ty, std::move(elem));
      } else {
        ValueRef vals_unowned = vec_vr.disowned();
        derived()->extract_element(vals_unowned, i, elem_ty, elem);
        derived()->encode_store_elem(std::move(addr), elem_ty, std::move(elem));
      }
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_fabs(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    if (is_vector(val_info.type)) {
      const bool is_64 = vector_info(val_info.type).second == Type::f64;
      map_elements(inst.result(), [&](u32, ValuePartRef &out, ValuePartRef &&e) {
        is_64 ? derived()->encode_fabsf64(std::move(e), out) : derived()->encode_fabsf32(std::move(e), out);
      }, inst.op(0));
      return true;
    }

    ValueRef src = this->val_ref(inst.op(0));
    ValueRef res = this->result_ref(inst.result());
    switch (val_info.type) {
      case Type::f32: return derived()->encode_fabsf32(src.part(0), res.part(0));
      case Type::f64: return derived()->encode_fabsf64(src.part(0), res.part(0));
      default: return false;
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_fsqrt(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    if (is_vector(val_info.type)) {
      const bool is_64 = vector_info(val_info.type).second == Type::f64;
      map_elements(inst.result(), [&](u32, ValuePartRef &out, ValuePartRef &&e) {
        is_64 ? derived()->encode_sqrtf64(std::move(e), out) : derived()->encode_sqrtf32(std::move(e), out);
      }, inst.op(0));
      return true;
    }

    ValueRef src = this->val_ref(inst.op(0));
    ValueRef res = this->result_ref(inst.result());
    switch (val_info.type) {
      case Type::f32: return derived()->encode_sqrtf32(src.part(0), res.part(0));
      case Type::f64: return derived()->encode_sqrtf64(src.part(0), res.part(0));
      default: return false;
    }
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_fminmax(
    RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64 is_max) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    const Type elem_ty = is_vector(val_info.type) ? vector_info(val_info.type).second : val_info.type;

    using EncodeFnTy =
        bool (Derived::*)(GenericValuePart &&, GenericValuePart &&, ValuePart &);
    EncodeFnTy fn;
    switch (elem_ty) {
      using enum Type;
      case f32: fn = is_max ? EncodeFnTy{&Derived::encode_maxnumf32} : EncodeFnTy{&Derived::encode_minnumf32}; break;
      case f64: fn = is_max ? EncodeFnTy{&Derived::encode_maxnumf64} : EncodeFnTy{&Derived::encode_minnumf64}; break;
      default: return false;
    }

    // Operands swapped: like LLVM, return the second operand for +0.0 / -0.0.
    if (is_vector(val_info.type)) {
      map_elements(inst.result(), [&](u32, ValuePartRef &out, ValuePartRef &&l, ValuePartRef &&r) {
        (derived()->*fn)(std::move(r), std::move(l), out);
      }, inst.op(0), inst.op(1));
      return true;
    }

    ValueRef lhs = this->val_ref(inst.op(1));
    ValueRef rhs = this->val_ref(inst.op(0));
    ValueRef res = this->result_ref(inst.result());
    ValuePartRef res_part = res.part(0);
    return (derived()->*fn)(lhs.part(0), rhs.part(0), res_part);
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_abort(RustAdaptor::IRInstRef, const ValInfo &, u64) {
    derived()->encode_trap();
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_cmpxchg(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr instr = this->adaptor->get_instruction(inst_ref);

    auto new_val = instr.op(2);
    Type val_ty = this->adaptor->type_of_ref(new_val);
    unsigned width = size_of_type(val_ty);
    if (width > 64) {
      return false;
    }

    unsigned width_idx;
    switch (width) {
    case 8: width_idx = 0; break;
    case 16: width_idx = 1; break;
    case 32: width_idx = 2; break;
    case 64: width_idx = 3; break;
    default: return false;
    }

    // ptr, cmp, new_val, old_val, success
    using EncodeFnTy = bool (Derived::*)(GenericValuePart &&,
                                         GenericValuePart &&,
                                         GenericValuePart &&,
                                         ValuePart &&,
                                         ValuePart &&);
    static constexpr auto fns = []() constexpr {
      using enum AtomicOrdering;
      std::array<EncodeFnTy[size_t(LAST) + 1], 4> res{};
      res[0][u32(Monotonic)] = &Derived::encode_cmpxchg_u8_monotonic;
      res[1][u32(Monotonic)] = &Derived::encode_cmpxchg_u16_monotonic;
      res[2][u32(Monotonic)] = &Derived::encode_cmpxchg_u32_monotonic;
      res[3][u32(Monotonic)] = &Derived::encode_cmpxchg_u64_monotonic;
      res[0][u32(Acquire)] = &Derived::encode_cmpxchg_u8_acquire;
      res[1][u32(Acquire)] = &Derived::encode_cmpxchg_u16_acquire;
      res[2][u32(Acquire)] = &Derived::encode_cmpxchg_u32_acquire;
      res[3][u32(Acquire)] = &Derived::encode_cmpxchg_u64_acquire;
      res[0][u32(Release)] = &Derived::encode_cmpxchg_u8_release;
      res[1][u32(Release)] = &Derived::encode_cmpxchg_u16_release;
      res[2][u32(Release)] = &Derived::encode_cmpxchg_u32_release;
      res[3][u32(Release)] = &Derived::encode_cmpxchg_u64_release;
      res[0][u32(AcquireRelease)] = &Derived::encode_cmpxchg_u8_acqrel;
      res[1][u32(AcquireRelease)] = &Derived::encode_cmpxchg_u16_acqrel;
      res[2][u32(AcquireRelease)] = &Derived::encode_cmpxchg_u32_acqrel;
      res[3][u32(AcquireRelease)] = &Derived::encode_cmpxchg_u64_acqrel;
      res[0][u32(SequentiallyConsistent)] = &Derived::encode_cmpxchg_u8_seqcst;
      res[1][u32(SequentiallyConsistent)] = &Derived::encode_cmpxchg_u16_seqcst;
      res[2][u32(SequentiallyConsistent)] = &Derived::encode_cmpxchg_u32_seqcst;
      res[3][u32(SequentiallyConsistent)] = &Derived::encode_cmpxchg_u64_seqcst;
      return res;
    }();

    auto ptr_ref = this->val_ref(instr.op(0));
    auto cmp_ref = this->val_ref(instr.op(1));
    auto new_ref = this->val_ref(new_val);
    auto res_val = this->result_ref(instr.result());
    auto res = this->result_ref(this->adaptor->get_instruction(inst_ref + 1).result());

    auto order = static_cast<AtomicOrdering>(instr.op(3).content());
    EncodeFnTy encode_fn = fns[width_idx][size_t(order)];
    assert(encode_fn && "invalid cmpxchg ordering");
    if (!(derived()->*encode_fn)(ptr_ref.part(0),
                                 cmp_ref.part(0),
                                 new_ref.part(0),
                                 res_val.part(0),
                                 res.part(0))) {
      return false;
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_atomicrmw(RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    const IR::Instr instr = this->adaptor->get_instruction(inst_ref);

    Type ty = this->adaptor->type_of_ref(instr.op(2));
    unsigned size = size_of_type(ty);
    // This is checked by the IR verifier.
    assert(size >= 8 && (size & (size - 1)) == 0 && "invalid atomicrmw size");

    auto bvt = val_info.type;

    // TODO: implement non-seq_cst orderings more efficiently
    // TODO: use more efficient implementation when the result is not used. On
    // x86-64, the current implementation gives many cmpxchg loops.
    bool (Derived::*fn)(GenericValuePart &&, GenericValuePart &&, ValuePart &&) =
        nullptr;
    switch (static_cast<AtomicRmwBinOp>(instr.op(0).content())) {
    case AtomicRmwBinOp::Xchg:
      // TODO: support f32/f64
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_xchg_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_xchg_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_xchg_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_xchg_u64_seqcst; break;
      case ptr: fn = &Derived::encode_atomic_xchg_u64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::Add:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_add_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_add_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_add_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_add_u64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::Sub:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_sub_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_sub_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_sub_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_sub_u64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::And:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_and_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_and_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_and_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_and_u64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::Nand:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_nand_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_nand_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_nand_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_nand_u64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::Or:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_or_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_or_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_or_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_or_u64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::Xor:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_xor_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_xor_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_xor_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_xor_u64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::Min:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_min_i8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_min_i16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_min_i32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_min_i64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::Max:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_max_i8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_max_i16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_max_i32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_max_i64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::UMin:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_min_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_min_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_min_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_min_u64_seqcst; break;
      default: return false;
      }
      break;
    case AtomicRmwBinOp::UMax:
      switch (bvt) {
        using enum Type;
      case i8: fn = &Derived::encode_atomic_max_u8_seqcst; break;
      case i16: fn = &Derived::encode_atomic_max_u16_seqcst; break;
      case i32: fn = &Derived::encode_atomic_max_u32_seqcst; break;
      case i64: fn = &Derived::encode_atomic_max_u64_seqcst; break;
      default: return false;
      }
      break;
    default: return false;
    }

    auto ptr_ref = this->val_ref(instr.op(1));
    auto val_ref = this->val_ref(instr.op(2));
    auto res_ref = this->result_ref(instr.result());
    return (derived()->*fn)(ptr_ref.part(0), val_ref.part(0), res_ref.part(0));
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_fence(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr instr = this->adaptor->get_instruction(inst_ref);

    if (instr.op(1).content() == 0 /*= is single threaded*/) {
      // memory barrier only
      return true;
    }

    switch (static_cast<AtomicOrdering>(instr.op(0).content())) {
      using enum AtomicOrdering;
      case Acquire: derived()->encode_fence_acq(); break;
      case Release: derived()->encode_fence_rel(); break;
      case AcquireRelease: derived()->encode_fence_acqrel(); break;
      case SequentiallyConsistent: derived()->encode_fence_seqcst(); break;
      default: return false;
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  RustCompilerBase<Adaptor, Derived, Config>::SymRef
  RustCompilerBase<Adaptor, Derived, Config>::get_libfunc_sym(LibFunc func) {
    assert(func < LibFunc::MAX);
    SymRef &sym = libfunc_syms[static_cast<size_t>(func)];
    if (sym.valid()) [[likely]] {
      return sym;
    }

    std::string_view name = "???";
    switch (func) {
      using enum LibFunc;
      case divti3: name = "__divti3";
        break;
      case udivti3: name = "__udivti3";
        break;
      case modti3: name = "__modti3";
        break;
      case umodti3: name = "__umodti3";
        break;
      case fmod: name = "fmod";
        break;
      case fmodf: name = "fmodf";
        break;
      case fmodf16: name = "fmodf16";
        break;
      case floorf: name = "floorf";
        break;
      case floor: name = "floor";
        break;
      case ceilf: name = "ceilf";
        break;
      case ceil: name = "ceil";
        break;
      case roundf: name = "roundf";
        break;
      case round: name = "round";
        break;
      case nearbyintf: name = "nearbyintf";
        break;
      case nearbyint: name = "nearbyint";
        break;
      case rintf: name = "rintf";
        break;
      case rint: name = "rint";
        break;
      case lround: name = "lround";
        break;
      case lroundf: name = "lroundf";
        break;
      case memcpy: name = "memcpy";
        break;
      case memset: name = "memset";
        break;
      case memmove: name = "memmove";
      break;
      case memcmp: name = "memcmp";
      break;
      case resume: name = "_Unwind_Resume";
        break;
      case powisf2: name = "__powisf2";
        break;
      case powidf2: name = "__powidf2";
        break;
      case trunc: name = "trunc";
        break;
      case truncf: name = "truncf";
        break;
      case fma: name = "fma";
        break;
      case fmaf: name = "fmaf";
        break;
      case pow: name = "pow";
        break;
      case powf: name = "powf";
        break;
      case sin: name = "sin";
        break;
      case sinf: name = "sinf";
        break;
      case cos: name = "cos";
        break;
      case cosf: name = "cosf";
        break;
      case tan: name = "tan";
        break;
      case tanf: name = "tanf";
        break;
      case asin: name = "asin";
        break;
      case asinf: name = "asinf";
        break;
      case acos: name = "acos";
        break;
      case acosf: name = "acosf";
        break;
      case atan: name = "atan";
        break;
      case atanf: name = "atanf";
        break;
      case atan2: name = "atan2";
        break;
      case atan2f: name = "atan2f";
        break;
      case sinh: name = "sinh";
        break;
      case sinhf: name = "sinhf";
        break;
      case cosh: name = "cosh";
        break;
      case coshf: name = "coshf";
        break;
      case tanh: name = "tanh";
        break;
      case tanhf: name = "tanhf";
        break;
      case log: name = "log";
        break;
      case logf: name = "logf";
        break;
      case logl: name = "logl";
        break;
      case logf128: name = "logf128";
        break;
      case log2: name = "log2";
        break;
      case log2f: name = "log2f";
        break;
      case log10: name = "log10";
        break;
      case log10f: name = "log10f";
        break;
      case exp: name = "exp";
        break;
      case expf: name = "expf";
        break;
      case exp2: name = "exp2";
        break;
      case exp2f: name = "exp2f";
        break;
      case modf: name = "modf";
        break;
      case modff: name = "modff";
        break;
      case frexp: name = "frexp";
        break;
      case frexpf: name = "frexpf";
        break;
      case trunctfsf2: name = "__trunctfsf2";
        break;
      case trunctfdf2: name = "__trunctfdf2";
        break;
      case extendsftf2: name = "__extendsftf2";
        break;
      case extenddftf2: name = "__extenddftf2";
        break;
      case eqtf2: name = "__eqtf2";
        break;
      case netf2: name = "__netf2";
        break;
      case gttf2: name = "__gttf2";
        break;
      case getf2: name = "__getf2";
        break;
      case lttf2: name = "__lttf2";
        break;
      case letf2: name = "__letf2";
        break;
      case unordtf2: name = "__unordtf2";
        break;
      case floatsitf: name = "__floatsitf";
        break;
      case floatditf: name = "__floatditf";
        break;
      case floatunsitf: name = "__floatunsitf";
        break;
      case floatunditf: name = "__floatunditf";
        break;
      case floattisf: name = "__floattisf";
        break;
      case floattidf: name = "__floattidf";
        break;
      case floatuntisf: name = "__floatuntisf";
        break;
      case floatuntidf: name = "__floatuntidf";
        break;
      case fixtfdi: name = "__fixtfdi";
        break;
      case fixunstfdi: name = "__fixunstfdi";
        break;
      case fixsfti: name = "__fixsfti";
        break;
      case fixdfti: name = "__fixdfti";
        break;
      case fixunssfti: name = "__fixunssfti";
        break;
      case fixunsdfti: name = "__fixunsdfti";
        break;
      case addtf3: name = "__addtf3";
        break;
      case subtf3: name = "__subtf3";
        break;
      case multf3: name = "__multf3";
        break;
      case divtf3: name = "__divtf3";
        break;
      default: TPDE_UNREACHABLE("invalid libfunc");
    }

    sym =
        this->assembler.sym_add_undef(name, tpde::Assembler::SymBinding::GLOBAL);
    return sym;
  }

  static tpde::Assembler::SymBinding convert_linkage(const Global &global) {
    if (global.flags.only_local)
      return tpde::Assembler::SymBinding::LOCAL;
    if (global.flags.weak_link)
      return tpde::Assembler::SymBinding::WEAK;
    return tpde::Assembler::SymBinding::GLOBAL;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::hook_post_func_sym_init() {
    global_symbols.clear();

    global_symbols.reserve(this->adaptor->get_globals().size());
    for (const Global &global: this->adaptor->get_globals()) {
      std::string_view name(global.name.data(), global.name.size());

      auto binding = convert_linkage(global);
      SymRef ref;
      if (global.thread_loc) {
        ref = this->assembler.sym_predef_tls(name, binding);
      } else if (global.flags.extern_link) {
        ref = this->assembler.sym_add_undef(name, binding);
      } else {
        ref = this->assembler.sym_predef_data(name, binding);
      }
      global_symbols.push_back(ref);
    }

    for (size_t i = 0; i < global_symbols.size(); ++i) {
      const Global& global = this->adaptor->get_globals()[i];
      if (global.flags.extern_link)
        continue;

      SymRef &sym = global_symbols[i];

      tpde::SectionKind kind;
      {
        bool needs_relocs = !global.relocations.empty();
        bool init_zero = !global.init;
        bool read_only = global.read_only;
        if (global.thread_loc) {
          kind = init_zero ? tpde::SectionKind::ThreadBSS : tpde::SectionKind::ThreadData;
        } else if (!read_only && init_zero) {
          assert(!needs_relocs && "BSS section must not have relocations");
          kind = tpde::SectionKind::BSS;
        } else if (read_only) {
          kind = needs_relocs ? tpde::SectionKind::DataRelRO : tpde::SectionKind::ReadOnly;
        } else {
          kind = tpde::SectionKind::Data;
        }
      }
      // Large globals get their own section, which makes allows parallel copying for the linker
      const bool own_section = !global.flags.only_local || global.size >= (64u << 10);
      SecRef sec = own_section ? this->assembler.create_section(kind)
                               : this->assembler.get_default_section(kind);

      if (global.init) {
        u32 off;
        this->assembler.sym_def_predef_data(sec, sym, global.data, global.align, &off);
        for (const Relocation &reloc: global.relocations) {
          if (IR::Operand(reloc.slot).is_global()) {
            SymRef &target = global_symbols[IR::Operand(reloc.slot).content()];
            this->assembler.reloc_abs(sec, target, off + reloc.offset, 0);
          } else if (IR::Operand(reloc.slot).is_func()) {
            SymRef target = this->ir_func_syms[IR::Operand(reloc.slot).content()];
            this->assembler.reloc_abs(sec, target, off + reloc.offset, 0);
          } else if (IR::Operand(reloc.slot).is_global_ptr()) {
            const auto &gp = this->adaptor->get_global_ptrs()[IR::Operand(reloc.slot).global_content()];
            SymRef &target = global_symbols[gp.global];
            this->assembler.reloc_abs(sec, target, off + reloc.offset, gp.offset);
          } else {
            assert(false);
          }
        }
      } else {
        this->assembler.sym_def_predef_zero(sec, sym, global.size, global.align);
      }
    }

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_br(RustAdaptor::IRInstRef instr, const ValInfo &, u64) {
    Base::generate_uncond_branch(cur_succs()[0]);

    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_switch(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);

    auto cond_ref = inst.op(0);
    u32 width = size_of_type(this->adaptor->type_of_ref(cond_ref));
    if (width > 64) {
      return false;
    }

    // Collect cases, their target block and sort them in ascending order.
    const std::span<const u32> succs = cur_succs();
    tpde::util::SmallVector<std::pair<u64, IRBlockRef>, 64> cases;
    size_t num_cases = inst.num_ops() - 1;
    assert(num_cases <= 200000);
    assert(succs.size() == num_cases + 1);
    cases.reserve(num_cases);
    for (size_t i = 0; i < num_cases; ++i) {
      // case values are constants (data2 = low 64 bit), a raw operand would only hold 29 bits
      cases.push_back(std::make_pair(
          static_cast<u64>(this->adaptor->const_value(inst.op(1 + i)).data2),
          succs[1 + i]));
    }
    std::sort(cases.begin(), cases.end(), [](const auto &lhs, const auto &rhs) {
      return lhs.first < rhs.first;
    });

    IRBlockRef def = succs[0];

    // cond must be ref-counted before generate_switch.
    ScratchReg cond_scratch = this->val_ref(cond_ref).part(0).into_scratch();
    this->generate_switch(std::move(cond_scratch), width, def, cases);
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_select(RustAdaptor::IRInstRef inst_ref, const ValInfo &val_info, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);

    if (is_vector(this->adaptor->type_of_ref(inst.op(0)))) {
      // Mask vector condition, the select only looks at the lowest bit of a lane.
      const auto fn = select_fn(vector_info(val_info.type).second);
      map_elements(inst.result(), [&](u32, ValuePartRef &out, ValuePartRef &&c, ValuePartRef &&l, ValuePartRef &&r) {
        (derived()->*fn)(std::move(c), std::move(l), std::move(r), out);
      }, inst.op(0), inst.op(1), inst.op(2));
      return true;
    }
    if (is_vector(val_info.type)) {
      // Bool condition, select whole vector parts.
      ValuePartRef cond = this->val_ref(inst.op(0)).part(0).into_temporary();
      auto lhs = this->val_ref(inst.op(1));
      auto rhs = this->val_ref(inst.op(2));
      auto res = this->result_ref(inst.result());
      auto parts = this->adaptor->val_parts(val_info);
      for (u32 i = 0, n = parts.count(); i != n; ++i) {
        if (is_vector(parts.type(i))) {
          derived()->encode_select_v2u64(cond.get_unowned_ref(), lhs.part(i), rhs.part(i), res.part(i));
        } else {
          ValuePartRef res_part = res.part(i);
          (derived()->*select_fn(parts.type(i)))(cond.get_unowned_ref(), lhs.part(i), rhs.part(i), res_part);
        }
      }
      return true;
    }

    auto [cond_vr, cond] = this->val_ref_single(inst.op(0));
    auto lhs = this->val_ref(inst.op(1));
    auto rhs = this->val_ref(inst.op(2));

    auto res = this->result_ref(inst.result());

    switch (val_info.type) {
      using enum Type;
      case Bool:
      case i8:
      case i16:
      case i32:
        derived()->encode_select_i32(
            std::move(cond), lhs.part(0), rhs.part(0), res.part(0));
        break;
      case i64:
      case ptr:
        derived()->encode_select_i64(
            std::move(cond), lhs.part(0), rhs.part(0), res.part(0));
        break;
      case f32:
        derived()->encode_select_f32(
            std::move(cond), lhs.part(0), rhs.part(0), res.part(0));
        break;
      case f64:
        derived()->encode_select_f64(
            std::move(cond), lhs.part(0), rhs.part(0), res.part(0));
        break;
      case i128: {
        derived()->encode_select_i128(std::move(cond),
                                      lhs.part(0),
                                      lhs.part(1),
                                      rhs.part(0),
                                      rhs.part(1),
                                      res.part(0),
                                      res.part(1));
        break;
      }
      default: TPDE_UNREACHABLE("invalid select basic type"); break;
    }
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_unreachable(RustAdaptor::IRInstRef, const ValInfo &, u64) {
    derived()->encode_trap();
    this->release_regs_after_return();
    return true;
  }

  template<typename Adaptor, typename Derived, typename Config>
  bool RustCompilerBase<Adaptor, Derived, Config>::compile_copysign(RustAdaptor::IRInstRef inst_ref, const ValInfo &, u64) {
    const IR::Instr inst = this->adaptor->get_instruction(inst_ref);
    Type type = this->adaptor->type_of_ref(inst.op(0));

    using EncodeFnTy = bool (Derived::*)(
        GenericValuePart &&, GenericValuePart &&, ValuePart &&);
    EncodeFnTy fn;
    switch (type) {
      case Type::f32:
        fn = &Derived::encode_copysignf32;
        break;
      case Type::f64:
        fn = &Derived::encode_copysignf64;
        break;
      default:
        assert(false);
    }

    auto lhs = this->val_ref(inst.op(0));
    auto rhs = this->val_ref(inst.op(1));
    auto res = this->result_ref(inst.result());
    return (derived()->*fn)(lhs.part(0), rhs.part(0), res.part(0));
  }
}
