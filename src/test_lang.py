import unittest
import subprocess
import sys
import tempfile
from pathlib import Path
from contextlib import redirect_stdout
import io
import zipfile
import os
from lang import LangError, VirtualMachine, build_bytecode, compile_source, decode_bytecode, encode_bytecode
from mclang import CppGenerator, prepare_headers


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

    def test_std_string(self):
        source = "import std; func main:int(){value s:string=string('hello');return s.size();}"
        program = compile_source(source)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        self.assertEqual(vm.call_entry("main", []), 5)

    def test_std_file(self):
        with tempfile.TemporaryDirectory() as directory:
            target = (Path(directory) / "data.txt").as_posix()
            source = f'import std; func main:int(){{file.init("{target}");value s:string=string("hello");file.overwrite(s);return file.size();}}'
            program = compile_source(source)
            vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
            self.assertEqual(vm.call_entry("main", []), 5)
            self.assertEqual(Path(target).read_text(encoding="utf-8"), "hello")

    def test_export_import_symbol_and_runtime_library(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "math.lang").write_text("export\nfunc helper:static int(int a,int b){return a+b;}\nfunc add:public int(int a,int b){return helper(a,b);}\n", encoding="utf-8")
            (root / "main.lang").write_text("import math;\nfunc main:int(){return add(20,22);}\n", encoding="utf-8")
            compiler = Path(__file__).with_name("compiler.py")
            runner = Path(__file__).with_name("runner.py")
            built = subprocess.run([sys.executable, str(compiler), str(root / "main.lang")], capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            self.assertTrue((root / "math.symbol").is_file())
            symbols = (root / "math.symbol").read_text(encoding="utf-8")
            self.assertIn("add|函数|_Faddii", symbols)
            self.assertNotIn("helper|函数", symbols)
            ran = subprocess.run([sys.executable, str(runner), str(root / "main.lbc")], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertEqual(ran.stdout.strip(), "42")
            (root / "bad.lang").write_text("import math;\nfunc main:int(){return helper(1,2);}\n", encoding="utf-8")
            rejected = subprocess.run([sys.executable, str(compiler), str(root / "bad.lang")], capture_output=True, text=True)
            self.assertNotEqual(rejected.returncode, 0)

    def test_conditions_loops_switch_and_bytecode_jumps(self):
        source = """
            func main:int(){
                value i:int=0;
                value total:int=0;
                while i < 6; {
                    i=i+1;
                    if i == 2; { continue; }
                    elif i => 5; { break; }
                    else { total=total+i; }
                }
                switch(total){
                    case 8 { return 42; }
                    case default { return 0; }
                }
            }
        """
        program = compile_source(source)
        self.assertEqual(program.call("main", []), 42)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        self.assertEqual(vm.call_entry("main", []), 42)

    def test_logic_and_invalid_nested_loop(self):
        program = compile_source("func main:int(){if not false and true;{return 1;}else{return 0;}}")
        self.assertEqual(program.call("main", []), 1)
        with self.assertRaises(LangError):
            compile_source("func main:int(){loop{loop{break;}break;}return 0;}")

    def test_non_type_space_and_symbol(self):
        source = "class Tools{func answer:public int(){return 42;}}func main:int(){return Tools.answer();}"
        program = compile_source(source)
        symbols = program.symbols()
        self.assertIn("_NI_CTools@_Fansweri", symbols)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        self.assertEqual(vm.call_entry("main", []), 42)
        with self.assertRaises(LangError):
            compile_source("class Tools{func answer:public int(){return 1;}}func main:int(){value t:Tools;return 0;}")

    def test_extended_std_string_output_and_object(self):
        source = """
            import std;
            func main:int(){
                value a:string=string("12");
                value b:string=string.int_str(30);
                value c:string=string.paste(a,b);
                value n:int=object.string_int(a);
                oiput.printf(c);
                return n+c.size();
            }
        """
        program = compile_source(source)
        vm = VirtualMachine(decode_bytecode(encode_bytecode(build_bytecode(program))))
        output = io.StringIO()
        with redirect_stdout(output): result = vm.call_entry("main", [])
        self.assertEqual(output.getvalue(), "1230")
        self.assertEqual(result, 16)
        with self.assertRaises(LangError):
            compile_source("import std;func main:int(){value f:file;return 0;}")

    def test_cpp_translation_and_header_zip_install(self):
        source = "func main:int(){value x:int=2;if x==2;{return 0;}else{return 1;}}"
        program = compile_source(source)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve(); incoming = root / "incoming"; work = root / "work"
            incoming.mkdir()
            with zipfile.ZipFile(incoming / "header.zip", "w") as bundle:
                bundle.writestr("custom.hpp", "#pragma once\n")
            previous = Path.cwd()
            try:
                os.chdir(incoming)
                headers = prepare_headers(work)
            finally: os.chdir(previous)
            self.assertFalse((incoming / "header.zip").exists())
            self.assertTrue((work / "header.zip").is_file())
            self.assertTrue((headers / "custom.hpp").is_file())
            output = work / "program.cpp"
            cpp = CppGenerator(program, headers, output).generate()
            self.assertIn('#include "header/custom.hpp"', cpp)
            self.assertIn("int main()", cpp)


if __name__ == "__main__": unittest.main()
