use crate::shared::ffi::Function;
use crate::shared::ir::{BasicBlock, InstructionKind, ModuleTpde, Type, Value, size_of_type};
use crate::shared::{ffi, ir};

const PART_COUNT: usize = 4;
#[derive(Clone)]
/// we can restrict this to small values as we don't promote larger structs/vecs
struct Part {
    offset: u8,
    ty: Type,
}
#[derive(Clone)]
struct Access {
    parts: [Part; PART_COUNT],
    len: u8,
    escaped: bool,
}
struct MemCopy {
    src: u32,
    dst: u32,
}
struct Analysis {
    referring: Vec<Option<(u32, u32)>>,
    accesses: Vec<Access>,
}
struct Promoted {
    analysis: Analysis,
    first_var: Vec<Option<u32>>,
}
struct Defs(Vec<u32>);

impl ModuleTpde {
    /// Implements alloca promotion based on the algorithm described in
    /// Braun et al. Simple and Efficient Construction of Static Single
    /// Assignment Form
    /// for purely sealed blocks and only for promotable allocas
    /// We iterate twice, once to find all the load and stores and again to promote them
    pub fn promote_allocas(&mut self) {
        for func_id in 0..self.functions.len() {
            let func = &self.functions[func_id];
            if func.flags.dead || func.allocas.is_empty() {
                continue;
            }

            let order = dominating_order(func);
            let analysis = self.analyze(&order, func_id);

            let mut current_def = Defs::new();
            let mut first_var = vec![None; func.allocas.len()];
            {
                let bb_len = func.basic_blocks.len();
                for (a, access) in analysis.accesses.iter().enumerate() {
                    if !access.escaped && access.len > 0 {
                        first_var[a] = Some(current_def.add_val(bb_len));
                        for _ in 1..access.len {
                            current_def.add_val(bb_len);
                        }
                    }
                }
                if current_def.empty() {
                    continue;
                }
            }
            let promoted = Promoted {
                analysis,
                first_var,
            };

            let func = &self.functions[func_id];
            fill_current_def(func, &order, &promoted, &mut current_def);
            let preds = func.build_predecessor();
            self.promote(func_id, &order, &promoted, preds, current_def);
            let renamed = remove_trivial_phis(&mut self.functions[func_id], &order);
            self.fold_constants(func_id as u32, &renamed);
        }
    }

    fn analyze(&self, order: &[usize], func_id: usize) -> Analysis {
        let func = &self.functions[func_id];
        let mut analysis = Analysis {
            // tracks if a slot refers to an alloca
            referring: vec![None; func.slots.len()],
            accesses: vec![Access::EMPTY; func.allocas.len()],
        };

        let escape = |analysis: &mut Analysis, val: u32| match Value::from_ffi(val) {
            Value::Alloc(a) => analysis.accesses[a as usize].escaped = true,
            Value::Slot(_, p) if let Some((a, _)) = analysis.referring[p as usize] => {
                analysis.accesses[a as usize].escaped = true;
            }
            _ => {}
        };

        for &bb_ind in order {
            let bb = &func.basic_blocks[bb_ind];
            for inst in &func.instructions[bb.insts()] {
                let ops = &func.operands[inst.ops()];
                match inst.kind {
                    InstructionKind::GEP
                        if let Value::Alloc(a) = Value::from_ffi(ops[0])
                            && let Value::Raw(stride) = Value::from_ffi(ops[1])
                            && let Value::Const(c) = Value::from_ffi(ops[2])
                            && let Ok(c) = u32::try_from(self.const_value(c).1)
                            && let Some(offset) = stride.checked_mul(c) =>
                    {
                        analysis.referring[inst.result as usize] = Some((a, offset));
                    }
                    InstructionKind::Load if let Value::Alloc(a) = Value::from_ffi(ops[0]) => {
                        let ty = func.slots[inst.result as usize].ty;
                        analysis.accesses[a as usize].track(0, ty);
                    }
                    InstructionKind::Store if let Value::Alloc(a) = Value::from_ffi(ops[1]) => {
                        let Some(ty) = self.type_of(ops[0], func) else {
                            unreachable!()
                        };
                        analysis.accesses[a as usize].track(0, ty);
                        escape(&mut analysis, ops[0]);
                    }
                    InstructionKind::Load
                        if let Value::Slot(_, p) = Value::from_ffi(ops[0])
                            && let Some((a, o)) = analysis.referring[p as usize]
                            && o < 128 =>
                    {
                        let ty = func.slots[inst.result as usize].ty;
                        analysis.accesses[a as usize].track(o as u8, ty);
                    }
                    InstructionKind::Store
                        if let Value::Slot(_, p) = Value::from_ffi(ops[1])
                            && let Some((a, o)) = analysis.referring[p as usize]
                            && o < 128 =>
                    {
                        let Some(ty) = self.type_of(ops[0], func) else {
                            unreachable!()
                        };
                        analysis.accesses[a as usize].track(o as u8, ty);
                        escape(&mut analysis, ops[0]);
                    }
                    // InstructionKind::Copy
                    // if let Value::Alloc(dst) = Value::from_ffi(ops[0])
                    // && let Value::Alloc(src) = Value::from_ffi(ops[1])
                    // => {
                    //     let Value::Const(c) = Value::from_ffi(ops[2]) else { unreachable!() };
                    //     analysis.copies.push(Copy { dst, src });
                    // }
                    _ => {
                        // If we don't find a supported case, the alloca escapes
                        ops.iter().for_each(|&op| escape(&mut analysis, op));
                    }
                }
            }
        }

        for &bb_ind in order {
            let bb = &func.basic_blocks[bb_ind];
            for phi in &func.phis[bb.phis()] {
                for [_, op] in func.operands[phi.values()].as_chunks().0 {
                    escape(&mut analysis, *op);
                }
            }
        }

        analysis
    }

    fn promote(
        &mut self,
        func_id: usize,
        order: &[usize],
        promoted: &Promoted,
        preds: Preds,
        mut current_def: Defs,
    ) {
        let func = &mut self.functions[func_id];
        let bb_len = func.basic_blocks.len();

        let mut local_vars = vec![u32::MAX; current_def.0.len() / bb_len];
        let mut touched: Vec<usize> = vec![];
        for &bb_ind in order {
            let bb = &func.basic_blocks[bb_ind];

            let insts_start = bb.insts_start as usize;
            for instr_index in insts_start..insts_start + bb.insts_len as usize {
                let instr = &mut func.instructions[instr_index];
                let start = instr.ops_start as usize;
                let ops = &mut func.operands[start..start + instr.ops_len as usize];
                let instr_kind = instr.kind;

                match instr_kind {
                    InstructionKind::Store if let Some((var, _)) = promoted.var(ops[1]) => {
                        if local_vars[var] == u32::MAX {
                            touched.push(var);
                        }
                        local_vars[var] = ops[0];
                        make_noop(instr);
                    }
                    InstructionKind::Load if let Some((var, ty)) = promoted.var(ops[0]) => {
                        instr.kind = InstructionKind::Mov;
                        instr.ops_len = 1;
                        let local_var = local_vars[var];
                        func.operands[start] = if local_var != u32::MAX {
                            local_var
                        } else {
                            let mut context = Context {
                                func,
                                preds: &preds,
                                current_def: &mut current_def,
                                var,
                                bb_len,
                                ty,
                            };
                            read_variable_recursive(&mut context, bb_ind)
                        };
                    }
                    // alloca of GEP is promoted so no longer need it
                    InstructionKind::GEP if promoted.is_promoted(instr.result) => make_noop(instr),
                    _ => {}
                }
            }

            for var in touched.drain(..) {
                local_vars[var] = u32::MAX;
            }
        }
    }
}

fn make_noop(instr: &mut ffi::Instruction) {
    instr.kind = InstructionKind::Noop;
    instr.ops_len = 0;
    instr.has_result = false;
}

struct Context<'a> {
    func: &'a mut Function,
    preds: &'a Preds,
    current_def: &'a mut Defs,
    var: usize,
    bb_len: usize,
    ty: Type,
}

fn read_variable(c: &mut Context, bb: usize) -> u32 {
    if let Some(&def) = c.current_def.def(c.var, c.bb_len, bb) {
        return def;
    }

    read_variable_recursive(c, bb)
}

fn write_variable(c: &mut Context, bb: usize, value: u32) {
    if let None = c.current_def.def(c.var, c.bb_len, bb) {
        *c.current_def.def_mut(c.var, c.bb_len, bb) = value;
    }
}

fn read_variable_recursive(c: &mut Context, bb: usize) -> u32 {
    // we're always sealed
    let cur_preds = c.preds.of(bb);

    let val = if cur_preds.is_empty() {
        return Value::new_inline_const(c.ty, 0).to_ffi();
    } else if cur_preds.len() == 1 {
        read_variable(c, cur_preds[0] as usize)
    } else {
        let phi = c
            .func
            .add_phi(BasicBlock::dummy(bb), c.ty, cur_preds.len() as u32);
        write_variable(c, bb, phi.to_ffi());
        add_phi_operands(c, bb, phi)
    };

    write_variable(c, bb, val);
    val
}

fn add_phi_operands(c: &mut Context, bb: usize, phi: Value) -> u32 {
    let cur_preds = c.preds.of(bb);
    for (pred_ind, &pred) in cur_preds.iter().enumerate() {
        let var = read_variable(c, pred as usize);
        c.func
            .set_phi_incoming(phi, pred_ind as u32, BasicBlock::dummy(pred as usize), var);
    }
    // we don't have use lists, so we do it afterwards
    phi.to_ffi()
}

impl Part {
    const EMPTY: Self = Self {
        offset: 0,
        ty: Type::Void,
    };
}
impl Access {
    const EMPTY: Self = Self {
        parts: [Part::EMPTY; PART_COUNT],
        len: 0,
        escaped: false,
    };

    fn track(&mut self, offset: u8, ty: Type) {
        if self.escaped {
            return;
        }
        let size = size_of_type(ty) as u8;
        let parts = &self.parts[..self.len as usize];
        for part in parts {
            if part.offset == offset && part.ty == ty {
                return;
            }
            let part_size = size_of_type(part.ty) as u8;
            // overlapping
            if offset < part.offset + part_size && part.offset < offset + size {
                self.escaped = true;
                return;
            }
        }
        if self.len as usize == PART_COUNT {
            self.escaped = true;
            return;
        }
        self.parts[self.len as usize] = Part { offset, ty };
        self.len += 1;
    }
}
impl Defs {
    fn new() -> Self {
        Defs(vec![])
    }
    fn empty(&self) -> bool {
        self.0.is_empty()
    }
    fn add_val(&mut self, count: usize) -> u32 {
        let i = (self.0.len() / count) as u32;
        self.0.resize(self.0.len() + count, u32::MAX);
        i
    }
    fn def(&self, var: usize, len: usize, bb: usize) -> Option<&u32> {
        let val = &self.0[var * len + bb];
        if val == &u32::MAX { None } else { Some(val) }
    }
    fn def_mut(&mut self, var: usize, len: usize, bb: usize) -> &mut u32 {
        &mut self.0[var * len + bb]
    }
}
impl Promoted {
    fn var(&self, ptr: u32) -> Option<(usize, Type)> {
        let Some((a, off)) = (match Value::from_ffi(ptr) {
            Value::Alloc(a) => Some((a, 0)),
            Value::Slot(_, s) => self.analysis.referring[s as usize],
            _ => None,
        }) else {
            return None;
        };

        let first = self.first_var[a as usize]? as usize;
        let access = &self.analysis.accesses[a as usize];
        assert!(!access.escaped); // otherwise it would be in first_var

        for i in 0..access.len as usize {
            let part = &access.parts[i];
            if part.offset == off as u8 {
                return Some((first + i, part.ty));
            }
        }

        unreachable!()
    }
    fn is_promoted(&self, result: u32) -> bool {
        self.analysis.referring[result as usize]
            .is_some_and(|(a, _)| self.first_var[a as usize].is_some())
    }
}

fn fill_current_def(
    func: &ffi::Function,
    order: &[usize],
    promoted: &Promoted,
    current_def: &mut Defs,
) {
    let bb_len = func.basic_blocks.len();
    for &bb_ind in order {
        for instr in &func.instructions[func.basic_blocks[bb_ind].insts()] {
            let ops = &func.operands[instr.ops()];

            if instr.kind == InstructionKind::Store
                && let Some(prom_var) = promoted.var(ops[1])
            {
                *current_def.def_mut(prom_var.0, bb_len, bb_ind) = ops[0];
            }
        }
    }
}

fn phi_index(func: &ffi::Function, value: u32) -> Option<usize> {
    let Value::Phi(_, block, index) = Value::from_ffi(value) else {
        return None;
    };
    Some((func.basic_blocks[block as usize].phi_start + index) as usize)
}

fn resolve(func: &ffi::Function, replaced: &[u32], mut value: u32) -> u32 {
    while let Some(phi) = phi_index(func, value)
        && replaced[phi] != NO_PHI
    {
        value = replaced[phi];
    }
    value
}

const NO_PHI: u32 = u32::MAX;
fn remove_trivial_phis(func: &mut ffi::Function, order: &[usize]) -> Vec<u32> {
    let mut replaced = vec![NO_PHI; func.phis.len()];
    let mut changed = true;
    let mut any = false;
    while changed {
        changed = false;
        for &bb_ind in order {
            let bb = &func.basic_blocks[bb_ind];
            for phi_ind in bb.phis() {
                if replaced[phi_ind] != NO_PHI {
                    continue;
                }
                let phi = &func.phis[phi_ind];
                let mut trivial = true;
                let mut same = None;
                for [_, value] in func.operands[phi.values()].as_chunks().0 {
                    let value = resolve(func, &replaced, *value);
                    if Some(value) == same || phi_index(func, value) == Some(phi_ind) {
                        continue;
                    }
                    if same.is_some() {
                        trivial = false;
                        break;
                    }
                    same = Some(value);
                }

                if trivial {
                    // just use a default value if it's just self referencing
                    replaced[phi_ind] =
                        same.unwrap_or_else(|| Value::new_inline_const(phi.ty, 0).to_ffi());
                    changed = true;
                    any = true;
                }
            }
        }
    }
    if !any {
        // nothing changed
        return vec![];
    }

    let mut renamed = vec![NO_PHI; func.phis.len()];
    for bb_ind in order {
        let bb = &mut func.basic_blocks[*bb_ind];
        let start = bb.phi_start as usize;
        let mut kept = 0;
        for index in bb.phis() {
            if replaced[index] == NO_PHI {
                renamed[index] = Value::Phi(ir::Function(0), *bb_ind as u32, kept as u32).to_ffi();
                func.phis[start + kept] = func.phis[index];
                kept += 1;
            } else {
                let value = resolve(func, &replaced, replaced[index]);
                renamed[index] = phi_index(func, value).map_or(value, |kept| renamed[kept]);
            }
        }
        func.basic_blocks[*bb_ind].phi_len = kept as u32;
    }
    renamed
}

fn dominating_order(func: &ffi::Function) -> Vec<usize> {
    let mut stack = vec![0];
    let mut seen = vec![false; func.basic_blocks.len()];

    let mut order = Vec::with_capacity(func.basic_blocks.len());
    while let Some(bb_ind) = stack.pop() {
        if std::mem::replace(&mut seen[bb_ind], true) {
            continue;
        }

        let bb = &func.basic_blocks[bb_ind];
        stack.extend(func.successors[bb.successors()].iter().map(|&s| s as usize));
        order.push(bb_ind);
    }
    order
}

struct Preds {
    preds_starts: Vec<u32>,
    preds_count: Vec<u32>,
    preds: Vec<u32>,
}
impl Preds {
    fn from(preds_starts: Vec<u32>, preds_count: Vec<u32>, preds: Vec<u32>) -> Self {
        Preds {
            preds_starts,
            preds_count,
            preds,
        }
    }
    #[inline(always)]
    fn of(&self, bb: usize) -> &[u32] {
        let start = self.preds_starts[bb] as usize;
        &self.preds[start..start + self.preds_count[bb] as usize]
    }
}
impl Function {
    fn build_predecessor(&self) -> Preds {
        let block_len = self.basic_blocks.len();

        let mut preds_count: Vec<u32> = vec![0; block_len];
        let mut all_preds_count: usize = 0;
        for bb in &self.basic_blocks {
            for &suc in &self.successors[bb.successors()] {
                preds_count[suc as usize] += 1;
            }
            all_preds_count += bb.suc_len as usize;
        }
        let mut preds_starts: Vec<u32> = vec![0; block_len];
        {
            let mut sum = 0;
            for (i, count) in preds_count.iter().enumerate() {
                preds_starts[i] = sum;
                sum += count;
            }
        }

        let mut preds: Vec<u32> = vec![0; all_preds_count];
        {
            let mut cur = preds_starts.clone();
            for (i, bb) in self.basic_blocks.iter().enumerate() {
                for &suc in &self.successors[bb.successors()] {
                    preds[cur[suc as usize] as usize] = i as u32;
                    cur[suc as usize] += 1;
                }
            }
        }

        Preds::from(preds_starts, preds_count, preds)
    }
}
