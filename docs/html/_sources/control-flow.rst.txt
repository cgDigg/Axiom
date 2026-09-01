条件与控制流
============

条件表达式
----------

比较运算符包括 ``==``、``!=``、``<``、``>``、``<=`` 和 ``>=``。
逻辑运算使用 ``and``、``or`` 和 ``not``，其中 ``and`` 与 ``or`` 会短路求值。

条件分支
--------

注意 ``if`` 和 ``elif`` 的条件后需要分号：

.. code-block:: text

   if score >= 90; {
       grade = 3;
   } elif score >= 60; {
       grade = 2;
   } else {
       grade = 1;
   }

循环
----

``while`` 在每次迭代前检查条件，``loop`` 创建无限循环：

.. code-block:: text

   value index:int = 0;
   while index < 10; {
       index = index + 1;
       if index == 5; {
           continue;
       }
       if index == 8; {
           break;
       }
   }

``break`` 可结束最近的循环或 ``switch``，``continue`` 进入最近循环的下一次迭代。

选择语句
--------

.. code-block:: text

   switch(value) {
       case 1 { return 10; }
       case 2 { return 20; }
       case default { return 0; }
   }

每个 ``case`` 的类型必须与 ``switch`` 值一致。

