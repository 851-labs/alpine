// Optional native adapter. Ask LLVM for the types and layout of one
// function. Never load or execute the module. Comparison lives in Blood.
#include <llvm/IR/Module.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Support/JSON.h>
#include <llvm/Support/SourceMgr.h>
#include <cstdlib>

using namespace llvm;

[[noreturn]] static void reject(const Twine& why) {
    errs() << why << "\n";
    std::exit(2);
}

struct Layout {
    const DataLayout& layout;
    json::Array fields;

    void field(Type* type, const std::string& path, uint64_t offset, StringRef mode,
               StringRef extension = "", uint64_t required = 0) {
        if (fields.size() >= 65536 || path.size() > 512)
            reject("layout exceeds supported size at " + path);
        if (type->isVectorTy() || (!type->isVoidTy() && !type->isSized()))
            reject("unsupported type at " + path);
        auto* record = dyn_cast<StructType>(type);
        auto* array = dyn_cast<ArrayType>(type);
        StringRef kind;
        uint64_t count = 0, stride = 0, bits = 0, size = 0, alignment = 0;
        if (record) {
            kind = record->isPacked() ? "packed" : "struct";
            count = record->getNumElements();
        } else if (array) {
            kind = "array";
            count = array->getNumElements();
            auto bytes = layout.getTypeAllocSize(array->getElementType());
            if (bytes.isScalable()) reject("scalable array at " + path);
            stride = bytes.getFixedValue();
        } else if (type->isIntegerTy()) {
            kind = "int";
            bits = type->getIntegerBitWidth();
        } else if (type->isFloatTy() || type->isDoubleTy()) {
            kind = "float";
            bits = type->isFloatTy() ? 32 : 64;
        } else if (type->isPointerTy() && !type->getPointerAddressSpace()) {
            kind = "ptr";
            bits = layout.getPointerSizeInBits();
        } else if (type->isVoidTy()) {
            kind = "void";
        } else reject("unsupported type at " + path);
        if (!type->isVoidTy()) {
            auto bytes = layout.getTypeAllocSize(type);
            if (bytes.isScalable()) reject("scalable type at " + path);
            size = bytes.getFixedValue();
            alignment = layout.getABITypeAlign(type).value();
        }
        fields.push_back(json::Object{{"path",path},{"kind",kind},{"mode",mode},
            {"extension",extension},{"offset",offset},{"size",size},{"alignment",alignment},
            {"required",required},{"count",count},{"stride",stride},{"bits",bits}});
        if (array)
            field(array->getElementType(), path+"[]", offset, "element");
        if (record) {
            auto* sl = layout.getStructLayout(record);
            for (unsigned i = 0; i < count; ++i)
                field(record->getElementType(i), path+"."+std::to_string(i),
                      offset+sl->getElementOffset(i).getFixedValue(), "field");
        }
    }

    void argument(Type* type, const std::string& path, AttributeSet attrs) {
        for (auto k : {Attribute::InReg, Attribute::InAlloca, Attribute::Preallocated,
                       Attribute::ByRef, Attribute::Nest, Attribute::SwiftSelf,
                       Attribute::SwiftError, Attribute::SwiftAsync})
            if (attrs.hasAttribute(k)) reject("unsupported ABI attribute at " + path);
        StringRef mode = "direct";
        if (auto* result = attrs.getStructRetType()) { mode = "sret"; type = result; }
        if (auto* value = attrs.getByValType()) { mode = "byval"; type = value; }
        auto align = attrs.getAlignment();
        field(type, path, 0, mode, attrs.hasAttribute(Attribute::SExt) ? "sign" :
              attrs.hasAttribute(Attribute::ZExt) ? "zero" : "", align ? align->value() : 0);
    }
};

int main(int argc, char** argv) {
    if (argc != 3) reject("usage: llvm-layout MODULE.ll SYMBOL");
    LLVMContext context;
    SMDiagnostic diagnostic;
    auto m = parseIRFile(argv[1], diagnostic, context);
    if (!m) { diagnostic.print(argv[0], errs()); return 2; }
    auto* f = m->getFunction(argv[2]);
    if (!f || f->hasLocalLinkage()) reject("missing external function");
    if (m->getDataLayoutStr().empty() || m->getTargetTriple().empty())
        reject("missing target or data layout");
    if (f->isVarArg() || f->getCallingConv() != CallingConv::C)
        reject("expected a non-variadic C function");
    Layout out{m->getDataLayout(), {}};
    auto attrs = f->getAttributes();
    out.argument(f->getReturnType(), "return", attrs.getRetAttrs());
    for (auto& arg : f->args()) {
        auto i = arg.getArgNo();
        out.argument(arg.getType(), "arg"+std::to_string(i), attrs.getParamAttrs(i));
    }
    outs() << json::Value(json::Object{{"version",1},{"target",m->getTargetTriple()},
        {"symbol",f->getName()},{"convention",f->getCallingConv()},
        {"fields",std::move(out.fields)}}) << "\n";
}
