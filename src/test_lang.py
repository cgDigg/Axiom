import unittest
from bytecode import VirtualMachine, build_bytecode, decode_bytecode, encode_bytecode
from lang import LangError, compile_source


class LanguageTests(unittest.TestCase):
    def test_arithmetic_variables_and_symbol(self):
        p = compile_source("func add:int(a:int,b:int){ value c:int=a+b; return c; }")
        self.assertEqual(p.call("add", [2, 3]), 5)
        self.assertIn("_Faddiii", p.symbols())

    def test_overload_and_mixed_numbers(self):
        p = compile_source("""
            func twice:int(a:int){ return a*2; }
            func twice:float(a:float){ return a*2; }
            func mixed:float(){ return twice(1.5)+2; }
        """)
        self.assertEqual(p.call("twice", [4]), 8)
        self.assertEqual(p.call("mixed", []), 5.0)

    def test_string_and_modulo(self):
        p = compile_source('func text:str(){ return "a"+"b"; } func rem:int(){ return 7//4; }')
        self.assertEqual(p.call("text", []), "ab")
        self.assertEqual(p.call("rem", []), 3)

    def test_type_error(self):
        with self.assertRaises(LangError): compile_source('func bad:int(){ return "x"+1; }')

    def test_return_required(self):
        with self.assertRaises(LangError): compile_source("func bad:int(){ value x:int=1; }")

    def test_binary_bytecode_round_trip(self):
        program = compile_source("func main:int(){ return add(20,22); } func add:int(a:int,b:int){ return a+b; }")
        binary = encode_bytecode(build_bytecode(program))
        self.assertTrue(binary.startswith(b"LANGLBC1"))
        vm = VirtualMachine(decode_bytecode(binary))
        self.assertEqual(vm.call_entry("main", []), 42)

    def test_const_array_index_and_size(self):
        source = "func main:int(){ value a:const int[4]={1,2,3,4}; return a[2]+a.size(); }"
        program = compile_source(source)
        self.assertEqual(program.call("main", []), 7)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        self.assertEqual(vm.call_entry("main", []), 7)

    def test_const_cannot_be_assigned(self):
        with self.assertRaises(LangError):
            compile_source("func main:int(){ value a:const int=1; a=2; return a; }")

    def test_class_init_and_method(self):
        source = """
            class Box {
                value number:int;
                function init:public int(value:int){ number=value; return 0; }
                func get:public int(){ return number; }
                func secret:private int(){ return number; }
            }
            func main:int(){ value box:Box=Box(9); return box.get(); }
        """
        program = compile_source(source)
        self.assertEqual(program.call("main", []), 9)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        self.assertEqual(vm.call_entry("main", []), 9)

    def test_private_method_rejected(self):
        with self.assertRaises(LangError):
            compile_source("class A{ function init:public int(){return 0;} func hidden:private int(){return 1;} } func main:int(){value a:A=A();return a.hidden();}")

    def test_public_member_and_array_assignment(self):
        source = """
            class Box { value number:public int; function init:public int(v:int){number=v;return 0;} }
            func main:int(){value b:Box=Box(1);b.number=5;value a:int[2]={2,3};a[0]=b.number;return a[0];}
        """
        program = compile_source(source)
        self.assertEqual(program.call("main", []), 5)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        self.assertEqual(vm.call_entry("main", []), 5)

    def test_private_member_rejected(self):
        with self.assertRaises(LangError):
            compile_source("class A{value x:private int;function init:public int(){x=1;return 0;}}func main:int(){value a:A=A();return a.x;}")

    def test_delayed_space_initialization_and_cpp_style_params(self):
        source = '''
            // 空间使用圆括号赋值进行初始化
            class ss {
                func init:public int(int a, str b) { // 两种值传入 init
                    return a;
                }
                func result:public int(){return 7;}
            }
            func main:int(){
                value a:ss;
                a=(3,"4");
                return a.result();
            }
        '''
        program = compile_source(source)
        self.assertEqual(program.call("main", []), 7)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        self.assertEqual(vm.call_entry("main", []), 7)

    def test_comment_and_tight_modulo_can_coexist(self):
        program = compile_source("func main:int(){// comment\n return 7//4; // result is 3\n}")
        self.assertEqual(program.call("main", []), 3)

    def test_canonical_modulo_and_single_argument_space_init(self):
        source = "class Box{function init:public int(int n){return n;}func get:public int(){return 8;}}func main:int(){value b:Box;b=(42);return b.get()+7%4;}"
        program = compile_source(source)
        self.assertEqual(program.call("main", []), 11)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        self.assertEqual(vm.call_entry("main", []), 11)


if __name__ == "__main__": unittest.main()
