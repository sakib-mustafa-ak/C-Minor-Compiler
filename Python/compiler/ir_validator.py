"""Validate independent IR before displaying it or handing it to a backend."""

from . import ir


class IRValidationError(Exception):
    """A compiler defect in the generated IR."""


def validate_ir(module: ir.Module) -> None:
    functions = {}
    names = set()
    identities = set()
    for function in module.functions:
        if (type(function.identity) is not int or function.identity <= 0
                or function.identity in functions or not function.name or function.name in names):
            raise IRValidationError(f"invalid or duplicate function identity/name: {function.name}")
        if function.result not in {"int", "void"}:
            raise IRValidationError(f"{function.name}: invalid function result category")
        functions[function.identity] = function
        names.add(function.name)
        identities.add(function.identity)
    main = next((fn for fn in functions.values() if fn.name == "main"), None)
    if main is None or main.result != "int" or main.parameters:
        raise IRValidationError("module must define int main(void)")
    for function in module.functions:
        FunctionValidator(function, functions, identities).run()


class FunctionValidator:
    def __init__(self, function: ir.Function, functions: dict[int, ir.Function], identities: set[int]):
        self.function = function
        self.functions = functions
        self.identities = identities
        self.slots = {}
        self.blocks = {}
        self.predecessors = {}
        self.definitions = {}
        self.merge_writes = {}

    def fail(self, message: str) -> None:
        raise IRValidationError(f"{self.function.name}: {message}")

    def run(self) -> None:
        self.check_slots()
        order = self.check_cfg()
        dominates = self.dominance(order)
        for label, block in self.blocks.items():
            for index, instruction in enumerate(block.instructions):
                self.register_instruction(instruction, label, index)
        for label, block in self.blocks.items():
            for index, instruction in enumerate((*block.instructions, block.terminator)):
                for operand in self.operands(instruction):
                    if type(operand) is ir.Constant:
                        if type(operand.value) is not int or not -(2**31) <= operand.value < 2**31:
                            self.fail(f"{label}: constant outside signed 32-bit range")
                    elif type(operand) is ir.Temp and type(operand.identity) is int:
                        definition = self.definitions.get(operand.identity)
                        if definition is None:
                            self.fail(f"{label}: undefined temporary t{operand.identity}")
                        defined_at, position = definition
                        if defined_at == label:
                            available = position < index
                        else:
                            available = dominates(defined_at, label)
                        if not available:
                            self.fail(f"{label}: temporary t{operand.identity} is not available")
                    else:
                        self.fail(f"{label}: invalid integer operand")
                if isinstance(instruction, ir.Read) and self.slots[instruction.slot].kind == "merge":
                    self.check_merge_read(instruction.slot, label, index)

    def check_slots(self) -> None:
        fn = self.function
        for slot in fn.slots:
            if (type(slot.identity) is not int or slot.identity == 0 or slot.identity in self.slots
                    or slot.kind not in {"local", "parameter", "merge"}
                    or (slot.identity < 0) != (slot.kind == "merge")):
                self.fail(f"invalid or duplicate slot {slot.identity}")
            if slot.identity > 0:
                if slot.identity in self.identities:
                    self.fail(f"reused declaration identity {slot.identity}")
                self.identities.add(slot.identity)
            self.slots[slot.identity] = slot
        parameters = {s.identity for s in fn.slots if s.kind == "parameter"}
        if (len(fn.parameters) > 6 or any(type(parameter) is not int for parameter in fn.parameters)
                or len(fn.parameters) != len(parameters) or set(fn.parameters) != parameters):
            self.fail("parameter list disagrees with parameter storage")

    def check_cfg(self) -> list[str]:
        fn = self.function
        for block in fn.blocks:
            if not block.label or block.label in self.blocks:
                self.fail(f"empty or duplicate block label {block.label!r}")
            self.blocks[block.label] = block
            self.predecessors[block.label] = set()
        if fn.entry not in self.blocks:
            self.fail("missing entry block")
        for label, block in self.blocks.items():
            if not isinstance(block.terminator, (ir.Branch, ir.Jump, ir.Return)):
                self.fail(f"{label}: missing or invalid terminator")
            if isinstance(block.terminator, ir.Return) and (
                    (block.terminator.value is None) != (fn.result == "void")):
                self.fail(f"{label}: return category disagrees with function signature")
            for target in ir.successors(block.terminator):
                if target not in self.blocks:
                    self.fail(f"{label}: unknown branch target {target!r}")
                if target == fn.entry:
                    self.fail(f"{label}: branch to function entry")
                self.predecessors[target].add(label)
        visited = set()
        postorder = []
        pending = [(fn.entry, False)]
        while pending:
            label, expanded = pending.pop()
            if expanded:
                postorder.append(label)
            elif label not in visited:
                visited.add(label)
                pending.append((label, True))
                pending.extend((target, False) for target in ir.successors(self.blocks[label].terminator))
        if len(visited) != len(self.blocks):
            self.fail("function contains unreachable blocks")
        return postorder[::-1]

    def dominance(self, order: list[str]):
        # Meet predecessor paths in reverse postorder to compute immediate dominators.
        rank = {label: index for index, label in enumerate(order)}
        entry = self.function.entry
        parent = {entry: entry}

        def meet(left, right):
            while left != right:
                if rank[left] > rank[right]:
                    left = parent[left]
                else:
                    right = parent[right]
            return left

        changed = True
        while changed:
            changed = False
            for label in order[1:]:
                known = (pred for pred in self.predecessors[label] if pred in parent)
                common = next(known)
                for pred in known:
                    common = meet(common, pred)
                if parent.get(label) != common:
                    parent[label] = common
                    changed = True

        children = {label: [] for label in order}
        for label in order[1:]:
            children[parent[label]].append(label)
        entered, exited = {}, {}
        pending = [(entry, False)]
        while pending:
            label, expanded = pending.pop()
            if expanded:
                exited[label] = len(entered)
            else:
                entered[label] = len(entered)
                pending.append((label, True))
                pending.extend((child, False) for child in children[label])
        return lambda source, target: entered[source] <= entered[target] < exited[source]

    def register_instruction(self, instruction: ir.Instruction, label: str, index: int) -> None:
        match instruction:
            case ir.Read(_, slot) | ir.Write(slot, _):
                if type(slot) is not int or slot not in self.slots:
                    self.fail(f"{label}: unknown slot {slot}")
                if isinstance(instruction, ir.Write) and self.slots[slot].kind == "merge":
                    self.merge_writes[slot, label] = index
            case ir.Unary(operator=operator):
                if operator not in ir.UNARY_OPERATORS:
                    self.fail(f"{label}: invalid unary operator {operator!r}")
            case ir.Binary(operator=operator):
                if operator not in ir.BINARY_OPERATORS:
                    self.fail(f"{label}: invalid binary operator {operator!r}")
            case ir.Call(result, function, arguments):
                target = self.functions.get(function) if type(function) is int else None
                if target is None:
                    self.fail(f"{label}: unknown callee #{function}")
                if len(arguments) != len(target.parameters):
                    self.fail(f"{label}: call arity disagrees with {target.name}")
                if (result is None) != (target.result == "void"):
                    self.fail(f"{label}: call result disagrees with {target.name}")
            case _:
                self.fail(f"{label}: invalid instruction or misplaced terminator")
        if isinstance(instruction, ir.Write):
            return
        result = instruction.result
        if isinstance(instruction, ir.Call) and result is None:
            return
        if (type(result) is not ir.Temp or type(result.identity) is not int or result.identity <= 0
                or result.identity in self.definitions):
            self.fail(f"{label}: invalid or duplicate temporary definition")
        self.definitions[result.identity] = (label, index)

    @staticmethod
    def operands(instruction: ir.Instruction | ir.Terminator) -> tuple[ir.Operand, ...]:
        match instruction:
            case ir.Write(_, value) | ir.Unary(_, _, value) | ir.Branch(value, _, _):
                return (value,)
            case ir.Binary(_, _, left, right):
                return (left, right)
            case ir.Call(_, _, arguments):
                return arguments
            case ir.Return(value) if value is not None:
                return (value,)
            case _:
                return ()

    def check_merge_read(self, slot: int, label: str, index: int) -> None:
        if any(isinstance(instr, ir.Write) and instr.slot == slot
               for instr in self.blocks[label].instructions[:index]):
            return
        # A reverse path reaching entry without a store would read an unwritten merge slot.
        pending = [label]
        checked = {label}
        while pending:
            point = pending.pop()
            if point == self.function.entry:
                self.fail(f"{label}: merge slot {slot} may be read before a write")
            for pred in self.predecessors[point]:
                if (slot, pred) not in self.merge_writes and pred not in checked:
                    checked.add(pred)
                    pending.append(pred)
