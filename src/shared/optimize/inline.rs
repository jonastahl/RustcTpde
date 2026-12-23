use super::OptConfig;
use crate::shared::ffi;
use crate::shared::ffi::{BasicBlock, Instruction, InstructionReference, Phi, RangeRef};
use crate::shared::ir::{ArgKind, InstructionKind, ModuleTpde, Value};
use std::collections::BTreeSet;

impl ModuleTpde {
    pub fn inline_functions(&mut self, config: OptConfig) {
        // Inline functions bottom up
        // Inlinable functions:
        // - are leave functions -> call no other functions
        // - are marked always inlined or cheaper than the maximum specified cost
        // - has no byval arguments

        // info1 and info2 are not used during generation
        // we use info1 to store the follower of a block if it has to split up
        // after the inlining the value has no meaning and could be set back to the default
        // assumes that info1 is set to 0 in the beginning, maybe use this if we use it also in
        // further optimizations
        // for func in &mut self.functions {
        //     for bb in &mut func.basic_blocks {
        //         bb.info1 = 0;
        //     }
        // }

        let mut returns: Vec<ReturnSite> = vec![];

        // Used over hash set for determinism
        let mut to_optimize: BTreeSet<u32> = BTreeSet::new();
        let mut pending: Vec<u32> = vec![];

        for &f in self.postorder().iter().rev() {
            // only fold a function once all of it's callees are removed
            if self.functions[f].calling == 0 {
                if to_optimize.remove(&(f as u32)) {
                    self.fold_constants(f as u32, &[]);
                }
                if config.promote {
                    self.promote_allocas(f);
                }
            } else {
                pending.push(f as u32);
            }

            let inline = is_inlinable(&self.functions[f], config.inline_cost);
            let mut all_inlined = true;

            for site in std::mem::take(&mut self.functions[f].called_by) {
                if site.func as usize == f {
                    continue;
                }

                let [caller, callee] = self
                    .functions
                    .get_disjoint_mut([site.func as usize, f])
                    .expect("Self recursive function already skipped");

                if inline {
                    all_inlined &= inline_call(caller, callee, &site, &mut returns);
                    to_optimize.insert(site.func);
                }

                caller.calling -= 1;
            }

            if inline {
                let func = &mut self.functions[f];
                func.flags.dead = all_inlined && func.flags.only_local && !func.flags.never_delete;
            }
        }

        for f in pending {
            if to_optimize.contains(&f) {
                self.fold_constants(f, &[]);
            }
            if config.promote {
                self.promote_allocas(f as usize);
            }
        }
    }

    /// build cheap postorder not taking into account cycles
    fn postorder(&self) -> Vec<usize> {
        let n = self.functions.len();

        let mut order = Vec::with_capacity(n);
        let mut visited = vec![false; n];
        let mut stack: Vec<(usize, usize)> = vec![];

        for root in 0..n {
            if std::mem::replace(&mut visited[root], true) {
                continue;
            }
            stack.push((root, 0));

            while let Some((f, i)) = stack.last_mut() {
                if let Some(InstructionReference { func, .. }) =
                    self.functions[*f].called_by.get(*i)
                {
                    *i += 1;
                    if !std::mem::replace(&mut visited[*func as usize], true) {
                        stack.push((*func as usize, 0));
                    }
                } else {
                    order.push(*f);
                    stack.pop();
                }
            }
        }

        order
    }
}

fn replace_phi_predecessor(func: &mut ffi::Function, from: u32, to: u32) {
    if func.phis.is_empty() {
        return;
    }
    let new_block = &func.basic_blocks[to as usize];
    let (from, to) = (Value::new_raw(from).to_ffi(), Value::new_raw(to).to_ffi());

    for &target in &func.successors[new_block.successors()] {
        let target = &func.basic_blocks[target as usize];
        for phi in target.phis(&func.phi_ids, &func.phis) {
            let incoming = &mut func.operands
                [phi.incoming.start as usize..(phi.incoming.start + phi.incoming.len * 2) as usize];
            for block in incoming.iter_mut().step_by(2) {
                if *block == from {
                    *block = to;
                }
            }
        }
    }
}

// Inline this call, returns if it could be inlined or not
fn inline_call(
    caller: &mut ffi::Function,
    callee: &ffi::Function,
    site: &InstructionReference,
    returns: &mut Vec<ReturnSite>,
) -> bool {
    let (block, offset) = {
        let (mut block, mut offset) = (site.block as usize, site.instr);
        while offset >= caller.basic_blocks[block].insts.len {
            offset -= caller.basic_blocks[block].insts.len;
            block = caller.basic_blocks[block].info1 as usize;
        }
        (block, offset)
    };
    let (insts_start, insts_len) = (
        caller.basic_blocks[block].insts.start,
        caller.basic_blocks[block].insts.len,
    );
    let call_idx = (insts_start + offset) as usize;

    let call = &caller.instructions[call_idx];
    let args_start = call.ops.start as usize + 1;
    let args_end = args_start + call.ops.len as usize - 1;
    if !can_inline_call(caller, callee, &caller.operands[args_start..args_end]) {
        return false;
    }

    // landing pads of the callee need its personality
    if callee.has_personality && !caller.has_personality {
        caller.has_personality = true;
        caller.personality = callee.personality;
    }
    caller.cost += callee.cost;

    // split up the block after the call, continuation gets all the successors
    let cont_idx = caller.basic_blocks.len() as u32;
    let cur = &mut caller.basic_blocks[block];
    cur.insts.len = offset + 1;
    let prev_cont = cur.info1;
    cur.info1 = cont_idx;
    let sucs = cur.sucs;

    caller.basic_blocks.push(BasicBlock {
        insts: RangeRef {
            start: call_idx as u32 + 1,
            len: insts_len - offset - 1,
        },
        phis: RangeRef::default(),
        sucs,
        info1: prev_cont,
        info2: 0,
    });
    replace_phi_predecessor(caller, block as u32, cont_idx);

    let results_bb = caller.basic_blocks.len();
    caller.basic_blocks.push(BasicBlock {
        insts: RangeRef::default(),
        phis: RangeRef::default(),
        sucs: RangeRef {
            start: caller.successors.len() as u32,
            len: 1,
        },
        info1: 0,
        info2: 0,
    });
    caller.successors.push(cont_idx);

    // switch to a br instruction jumping to the first basic block of the inlined function
    let cur = &mut caller.basic_blocks[block];
    cur.sucs.start = caller.successors.len() as u32;
    cur.sucs.len = 1;
    caller.successors.push(caller.basic_blocks.len() as u32);
    let call = &mut caller.instructions[call_idx];
    call.kind = InstructionKind::Br;
    call.ops.len = 0;

    let expected_slots: &[u32] = if call.has_result {
        let result = call.result;
        call.has_result = false;
        let next = &mut caller.instructions[call_idx + 1];
        if next.kind == InstructionKind::AddRet {
            next.kind = InstructionKind::Noop;
            next.has_result = false;
            &[result, next.result]
        } else {
            &[result]
        }
    } else {
        &[]
    };

    let offsets = InlineOffsets {
        allocas: caller.allocas.len() as u32,
        callee_infos: caller.callee_infos.len() as u32,
        slots: caller.slots.len() as u32,
        phis: caller.phis.len() as u32,
        phi_ids: caller.phi_ids.len() as u32,
        basic_blocks: caller.basic_blocks.len() as u32,
        successors: caller.successors.len() as u32,
        instructions: caller.instructions.len() as u32,
        operands: caller.operands.len() as u32,
    };

    returns.clear();

    // let's start copying the function
    copy_inline_function(caller, callee);

    let (ex_ops, new_ops) = caller.operands.split_at_mut(offsets.operands as usize);
    let argument_mapping = &ex_ops[args_start..args_end];
    for i in offsets.basic_blocks as usize..caller.basic_blocks.len() {
        map_block(
            &mut caller.basic_blocks[i],
            i as u32,
            &mut caller.instructions,
            new_ops,
            &mut caller.phis,
            &mut caller.phi_ids,
            &mut caller.successors,
            &callee.operands,
            argument_mapping,
            &offsets,
            returns,
            results_bb as u32,
        );
    }

    let bb = &mut caller.basic_blocks[results_bb];
    bb.insts.start = caller.instructions.len() as u32;
    bb.phis.start = caller.phi_ids.len() as u32;

    for (i, to) in expected_slots.iter().enumerate() {
        let from = if let [ret] = returns.as_slice() {
            caller.operands[ret.ops.start as usize + i]
        } else {
            let incoming_start = caller.operands.len() as u32;
            for ret in returns.iter() {
                let value = caller.operands[ret.ops.start as usize + i];
                caller.operands.push(Value::new_raw(ret.block).to_ffi());
                caller.operands.push(value);
            }
            let index = caller.phis.len() as u32;
            caller.phis.push(ffi::Phi {
                ty: caller.slots[*to as usize].ty,
                incoming: RangeRef {
                    start: incoming_start,
                    len: returns.len() as u32,
                },
            });
            bb.phis.len += 1;
            caller.phi_ids.push(index);
            Value::new_phi(index).to_ffi()
        };
        caller.instructions.push(ffi::Instruction {
            kind: InstructionKind::Mov,
            ops: RangeRef {
                start: caller.operands.len() as u32,
                len: 1,
            },
            has_result: true,
            result: *to,
        });
        caller.operands.push(from);
    }
    caller.instructions.push(ffi::Instruction {
        kind: InstructionKind::Br,
        ops: RangeRef {
            start: caller.operands.len() as u32,
            len: 0,
        },
        has_result: false,
        result: 0,
    });

    bb.insts.len = caller.instructions.len() as u32 - bb.insts.start;

    true
}

fn is_inlinable(f: &ffi::Function, max_cost: Option<u32>) -> bool {
    let cheap = max_cost.is_some_and(|max| f.cost <= max);
    let wanted = f.calling == 0 && (f.flags.always_inline || cheap);

    wanted && !f.basic_blocks.is_empty() && !f.args.iter().any(|arg| arg.kind == ArgKind::ByVal)
}

fn can_inline_call(caller: &ffi::Function, callee: &ffi::Function, args: &[u32]) -> bool {
    // stop at variadic arguments
    if args.len() != callee.args.len() {
        return false;
    }
    if callee.has_personality && caller.has_personality && callee.personality != caller.personality
    {
        return false;
    }
    true
}

struct ReturnSite {
    block: u32,
    ops: RangeRef,
}

struct InlineOffsets {
    allocas: u32,
    callee_infos: u32,
    slots: u32,
    phis: u32,
    phi_ids: u32,
    basic_blocks: u32,
    successors: u32,
    instructions: u32,
    operands: u32,
}

/// Transfer all the necessary information to the new caller functions
fn copy_inline_function(caller: &mut ffi::Function, callee: &ffi::Function) {
    caller.allocas.extend_from_slice(&callee.allocas);
    caller.callee_infos.extend_from_slice(&callee.callee_infos);

    caller.basic_blocks.extend_from_slice(&callee.basic_blocks);
    caller.successors.extend_from_slice(&callee.successors);
    caller.instructions.extend_from_slice(&callee.instructions);
    caller.operands.extend_from_slice(&callee.operands);
    caller.slots.extend_from_slice(&callee.slots);
    let phi_offset = caller.phis.len() as u32;
    caller.phis.extend_from_slice(&callee.phis);
    caller
        .phi_ids
        .extend(callee.phi_ids.iter().map(|&id| id + phi_offset));
}

// TODO reduce the amount of arguments
fn map_block(
    bb: &mut BasicBlock,
    block_index: u32,
    instructions: &mut [Instruction],
    operands: &mut [u32],
    phis: &mut [Phi],
    phi_ids: &[u32],
    successors: &mut Vec<u32>,
    callee_operands: &[u32],
    argument_mapping: &[u32],
    inline_offsets: &InlineOffsets,
    returns: &mut Vec<ReturnSite>,
    return_bb: u32,
) {
    bb.insts.start += inline_offsets.instructions;
    bb.phis.start += inline_offsets.phi_ids;
    bb.sucs.start += inline_offsets.successors;

    for suc in &mut successors[bb.successors()] {
        *suc += inline_offsets.basic_blocks;
    }

    {
        let start = bb.insts.start as usize;
        let end = start + bb.insts.len as usize;
        for instr in &mut instructions[start..end] {
            let returned = map_instruction(
                instr,
                block_index,
                operands,
                callee_operands,
                argument_mapping,
                inline_offsets,
                returns,
            );
            if returned {
                bb.sucs.start = successors.len() as u32;
                bb.sucs.len = 1;
                successors.push(return_bb);
            }
        }
    }

    {
        for index in bb.phi_index(phi_ids) {
            let phi = &mut phis[index];
            map_phi(phi, operands, argument_mapping, inline_offsets)
        }
    }
}

fn map_instruction(
    instr: &mut Instruction,
    block_index: u32,
    operands: &mut [u32],
    callee_operands: &[u32],
    argument_mapping: &[u32],
    inline_offsets: &InlineOffsets,
    returns: &mut Vec<ReturnSite>,
) -> bool {
    {
        let start = instr.ops.start as usize;
        let end = start + instr.ops.len as usize;
        for op in &mut operands[start..end] {
            map_operands(op, argument_mapping, inline_offsets);
        }
    }

    // map: call
    match instr.kind {
        InstructionKind::Call | InstructionKind::Invoke => {
            let info = instr.ops.start as usize + 1;

            // map the raw callee_info if the original callee is a val
            if matches!(
                Value::from_ffi(callee_operands[instr.ops.start as usize]),
                Value::Slot(..) | Value::Phi(..)
            ) {
                if matches!(
                    Value::from_ffi(operands[instr.ops.start as usize]),
                    Value::Func(_)
                ) {
                    // The argument made it a direct call, which has no callee info
                    operands.copy_within(
                        info + 1..instr.ops.start as usize + instr.ops.len as usize,
                        info,
                    );
                    instr.ops.len -= 1;
                } else {
                    operands[info] += inline_offsets.callee_infos;
                }
            }
        }
        InstructionKind::Ret => {
            returns.push(ReturnSite {
                block: block_index,
                ops: RangeRef {
                    start: instr.ops.start + inline_offsets.operands,
                    len: instr.ops.len,
                },
            });

            instr.kind = InstructionKind::Br;
            instr.ops.len = 0;
            return true;
        }
        _ => {}
    }

    // map the start ops of the operands
    instr.ops.start += inline_offsets.operands;
    if instr.has_result {
        instr.result += inline_offsets.slots;
    }
    false
}

fn map_operands(operand: &mut u32, argument_mapping: &[u32], inline_offsets: &InlineOffsets) {
    // map: val, alloca
    match Value::from_ffi(*operand) {
        Value::Slot(f, v) => {
            *operand = if v < argument_mapping.len() as u32 {
                argument_mapping[v as usize]
            } else {
                Value::Slot(f, v + inline_offsets.slots).to_ffi()
            };
        }
        Value::Alloc(a) => *operand = Value::Alloc(a + inline_offsets.allocas).to_ffi(),
        Value::Phi(f, ind) => *operand = Value::Phi(f, inline_offsets.phis + ind).to_ffi(),
        _ => {}
    };
}

fn map_phi(
    phi: &mut Phi,
    operands: &mut [u32],
    argument_mapping: &[u32],
    inline_offsets: &InlineOffsets,
) {
    let start = phi.incoming.start as usize;
    let incoming = &mut operands[start..start + phi.incoming.len as usize * 2];
    for block in incoming.iter_mut().step_by(2) {
        *block += inline_offsets.basic_blocks;
    }
    for val in incoming {
        map_operands(val, argument_mapping, inline_offsets);
    }
    phi.incoming.start += inline_offsets.operands;
}
