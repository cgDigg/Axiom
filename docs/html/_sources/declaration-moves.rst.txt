编译期声明实现搬移
==================

从 1.30.0 起，``@database`` 标记允许接收实现的函数或类，
``@datamove(::完整名称)`` 把当前声明的实现搬到该目标。
这是编译期 AST 变换：不移动文件，不在运行时复制代码，也不增加 VM 指令。
VM、混合 JIT 和 AOT 使用变换后的同一程序。

函数示例
--------

.. code-block:: text

   @database
   func answer:public int(value:int) {}

   @datamove(::answer)
   func implementation:public int(input:int) {
       return input + 1;
   }

   func main:int() {
       return answer(41);
   }

目标保留 ``answer`` 名称、参数位置与类型、返回类型和声明修饰符，原函数体被替换。
实现中的形参名称随函数体搬移，因此两边的形参名称可以不同。
源声明 ``implementation`` 被移除，其他代码继续调用它会报未定义函数。
实现内部对源函数的递归调用会改为目标调用。

目标使用从根开始的完整名称，例如 ``@datamove(::app::answer)``，
成员方法使用 ``@datamove(::Box::get)``。选择重载时，参数个数、每个参数类型、
返回类型和 public/private/static 属性必须严格一致；自由函数不能替换实例方法。
同一声明不能同时携带两个数据注解，同一目标也不能接受多个源实现。
目标不必先出现，但必须标有 database。没有源实现时，目标按普通声明检查，
例如非 void 的空函数仍会因缺少 return 而报错。

类示例
------

.. code-block:: text

   @database
   public class Box {}

   @datamove(::Box)
   public class BoxImplementation {
       value number:int = 0;
       func init:void(value:int) { self.number = value; }
       func get:int() { return self.number; }
   }

   func main:int() {
       value box:Box = Box(42);
       return box.get();
   }

目标类保留名称和声明属性；成员、方法、继承与友元声明整体替换为源类的内容。
方法归属目标类，self 访问目标实例。实现内部对源类自身类型和构造名称的引用会重新绑定。
类的 public/private/static、unsigned 属性必须匹配；源类名称在搬移后不再可用。
函数与类不能相互搬移。

``model<T> class`` 和函数名后的 ``<T>`` 模板可以搬移，
两边必须使用一致的模板参数声明和参数类型。变换发生在模板实例化之前。
函数级目标地址采用普通标识符；操作符方法可以随整个类一起搬移。

作用域、库与错误
----------------

搬移后的实现按目标的命名空间、成员归属和声明修饰符检查。
源函数之外的普通调用不会自动重命名；源实现依赖的其他声明也不会一起搬移。
需要它们时应在目标作用域提供相应声明，或者显式使用完整名称。
函数级搬移不转移源函数的 inline、const 等声明修饰符，目标自己的约束继续生效。
源文件中的语句位置会保留，用于调试映射。

带 database 的库接口需要提供对应源码以保留注解；符号表会标记源码需求。
已有 AXBIN 原生函数、C 扩展及 AXI 声明不能作为搬移实现。
跨源码文件的搬移仅作用于本次编译，不会修改依赖库文件本身。
生成库符号表时只导出归属该库的声明，源声明和依赖库的接口不会转导出。

目标不存在、未标记 database、签名不一致、类别或权限不一致、
重复搬移，以及把注解放到变量或语句上，均在编译时报告位置明确的错误。
