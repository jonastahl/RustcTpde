use crate::builder::Builder;
use rustc_codegen_ssa::traits::CoverageInfoBuilderMethods;
use rustc_middle::mir::coverage::CoverageKind;
use rustc_middle::ty::Instance;

impl<'tcx> CoverageInfoBuilderMethods<'tcx> for Builder<'_, '_, 'tcx> {
    fn add_coverage(&mut self, _instance: Instance<'tcx>, _kind: &CoverageKind) {
        todo!()
    }
}
