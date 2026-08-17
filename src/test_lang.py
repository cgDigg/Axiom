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


if __name__ == "__main__": unittest.main()
