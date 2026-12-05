source_filename = "cminor"
target triple = "x86_64-pc-linux-gnu"

define internal i32 @cm.fn.1(i32 %arg.2) {
entry.0:
  %slot.2 = alloca i32, align 4
  store i32 %arg.2, ptr %slot.2, align 4
  %t1 = load i32, ptr %slot.2, align 4
  %pred.1 = icmp slt i32 %t1, 2
  %t2 = zext i1 %pred.1 to i32
  %pred.2 = icmp ne i32 %t2, 0
  br i1 %pred.2, label %if.then.1, label %if.end.2
if.then.1:
  ret i32 1
if.end.2:
  %t3 = load i32, ptr %slot.2, align 4
  %t4 = load i32, ptr %slot.2, align 4
  %t5 = sub i32 %t4, 1
  %t6 = call i32 @cm.fn.1(i32 %t5)
  %t7 = mul i32 %t3, %t6
  ret i32 %t7
}

define internal i32 @cm.fn.3(i32 %arg.4, i32 %arg.5) {
entry.0:
  %slot.4 = alloca i32, align 4
  %slot.5 = alloca i32, align 4
  store i32 %arg.4, ptr %slot.4, align 4
  store i32 %arg.5, ptr %slot.5, align 4
  %t1 = load i32, ptr %slot.4, align 4
  %t2 = mul i32 %t1, 10
  %t3 = load i32, ptr %slot.5, align 4
  %t4 = add i32 %t2, %t3
  ret i32 %t4
}

define i32 @main() {
entry.0:
  %slot.7 = alloca i32, align 4
  %slot.8 = alloca i32, align 4
  %slot.9 = alloca i32, align 4
  %merge.1 = alloca i32, align 4
  %slot.10 = alloca i32, align 4
  %slot.11 = alloca i32, align 4
  %slot.12 = alloca i32, align 4
  %slot.13 = alloca i32, align 4
  %slot.14 = alloca i32, align 4
  %merge.2 = alloca i32, align 4
  %merge.3 = alloca i32, align 4
  %merge.4 = alloca i32, align 4
  %merge.5 = alloca i32, align 4
  store i32 1, ptr %slot.7, align 4
  %t1 = load i32, ptr %slot.7, align 4
  store i32 4, ptr %slot.7, align 4
  %t2 = add i32 %t1, 4
  store i32 %t2, ptr %slot.8, align 4
  store i32 1, ptr %slot.7, align 4
  %t3 = load i32, ptr %slot.7, align 4
  store i32 3, ptr %slot.7, align 4
  %t4 = call i32 @cm.fn.3(i32 %t3, i32 3)
  store i32 %t4, ptr %slot.9, align 4
  %t5 = load i32, ptr %slot.8, align 4
  %pred.1 = icmp ne i32 %t5, 5
  %t6 = zext i1 %pred.1 to i32
  %pred.2 = icmp ne i32 %t6, 0
  br i1 %pred.2, label %logic.skip.2, label %logic.rhs.1
logic.rhs.1:
  %t7 = load i32, ptr %slot.9, align 4
  %pred.3 = icmp ne i32 %t7, 13
  %t8 = zext i1 %pred.3 to i32
  %pred.4 = icmp ne i32 %t8, 0
  %t9 = zext i1 %pred.4 to i32
  store i32 %t9, ptr %merge.1, align 4
  br label %logic.join.3
logic.skip.2:
  store i32 1, ptr %merge.1, align 4
  br label %logic.join.3
logic.join.3:
  %t10 = load i32, ptr %merge.1, align 4
  %pred.5 = icmp ne i32 %t10, 0
  br i1 %pred.5, label %if.then.4, label %if.end.5
if.then.4:
  ret i32 1
if.end.5:
  store i32 0, ptr %slot.10, align 4
  store i32 0, ptr %slot.11, align 4
  br label %for.cond.6
for.cond.6:
  %t11 = load i32, ptr %slot.11, align 4
  %pred.6 = icmp slt i32 %t11, 5
  %t12 = zext i1 %pred.6 to i32
  %pred.7 = icmp ne i32 %t12, 0
  br i1 %pred.7, label %for.body.7, label %for.end.9
for.body.7:
  %t13 = load i32, ptr %slot.11, align 4
  %pred.8 = icmp eq i32 %t13, 1
  %t14 = zext i1 %pred.8 to i32
  %pred.9 = icmp ne i32 %t14, 0
  br i1 %pred.9, label %if.then.10, label %if.end.11
for.update.8:
  %t20 = load i32, ptr %slot.11, align 4
  %t21 = add i32 %t20, 1
  store i32 %t21, ptr %slot.11, align 4
  br label %for.cond.6
for.end.9:
  store i32 0, ptr %slot.12, align 4
  br label %while.cond.14
if.then.10:
  br label %for.update.8
if.end.11:
  %t15 = load i32, ptr %slot.11, align 4
  %pred.10 = icmp eq i32 %t15, 4
  %t16 = zext i1 %pred.10 to i32
  %pred.11 = icmp ne i32 %t16, 0
  br i1 %pred.11, label %if.then.12, label %if.end.13
if.then.12:
  br label %for.end.9
if.end.13:
  %t17 = load i32, ptr %slot.10, align 4
  %t18 = load i32, ptr %slot.11, align 4
  %t19 = add i32 %t17, %t18
  store i32 %t19, ptr %slot.10, align 4
  br label %for.update.8
while.cond.14:
  %t22 = load i32, ptr %slot.12, align 4
  %pred.12 = icmp slt i32 %t22, 3
  %t23 = zext i1 %pred.12 to i32
  %pred.13 = icmp ne i32 %t23, 0
  br i1 %pred.13, label %while.body.15, label %while.end.16
while.body.15:
  %t24 = load i32, ptr %slot.12, align 4
  %t25 = add i32 %t24, 1
  store i32 %t25, ptr %slot.12, align 4
  %t26 = load i32, ptr %slot.12, align 4
  %pred.14 = icmp eq i32 %t26, 2
  %t27 = zext i1 %pred.14 to i32
  %pred.15 = icmp ne i32 %t27, 0
  br i1 %pred.15, label %if.then.17, label %if.end.18
while.end.16:
  store i32 0, ptr %slot.14, align 4
  %pred.16 = icmp ne i32 0, 0
  br i1 %pred.16, label %logic.rhs.19, label %logic.skip.20
if.then.17:
  br label %while.cond.14
if.end.18:
  store i32 99, ptr %slot.13, align 4
  %t28 = load i32, ptr %slot.13, align 4
  %t29 = add i32 %t28, 1
  store i32 %t29, ptr %slot.13, align 4
  br label %while.cond.14
logic.rhs.19:
  %t30 = call i32 @cm.fn.1(i32 3)
  store i32 %t30, ptr %slot.14, align 4
  %pred.17 = icmp ne i32 %t30, 0
  %t31 = zext i1 %pred.17 to i32
  store i32 %t31, ptr %merge.2, align 4
  br label %logic.join.21
logic.skip.20:
  store i32 0, ptr %merge.2, align 4
  br label %logic.join.21
logic.join.21:
  %t32 = load i32, ptr %merge.2, align 4
  %pred.18 = icmp ne i32 %t32, 0
  br i1 %pred.18, label %if.then.22, label %if.end.23
if.then.22:
  ret i32 2
if.end.23:
  %pred.19 = icmp ne i32 1, 0
  br i1 %pred.19, label %logic.skip.25, label %logic.rhs.24
logic.rhs.24:
  store i32 5, ptr %slot.14, align 4
  %pred.20 = icmp ne i32 5, 0
  %t33 = zext i1 %pred.20 to i32
  store i32 %t33, ptr %merge.3, align 4
  br label %logic.join.26
logic.skip.25:
  store i32 1, ptr %merge.3, align 4
  br label %logic.join.26
logic.join.26:
  %t34 = load i32, ptr %merge.3, align 4
  %pred.21 = icmp eq i32 %t34, 0
  %t35 = zext i1 %pred.21 to i32
  %pred.22 = icmp ne i32 %t35, 0
  br i1 %pred.22, label %if.then.27, label %if.end.28
if.then.27:
  ret i32 3
if.end.28:
  %t36 = load i32, ptr %slot.10, align 4
  %pred.23 = icmp ne i32 %t36, 5
  %t37 = zext i1 %pred.23 to i32
  %pred.24 = icmp ne i32 %t37, 0
  br i1 %pred.24, label %logic.skip.30, label %logic.rhs.29
logic.rhs.29:
  %t38 = call i32 @cm.fn.1(i32 5)
  %pred.25 = icmp ne i32 %t38, 120
  %t39 = zext i1 %pred.25 to i32
  %pred.26 = icmp ne i32 %t39, 0
  %t40 = zext i1 %pred.26 to i32
  store i32 %t40, ptr %merge.4, align 4
  br label %logic.join.31
logic.skip.30:
  store i32 1, ptr %merge.4, align 4
  br label %logic.join.31
logic.join.31:
  %t41 = load i32, ptr %merge.4, align 4
  %pred.27 = icmp ne i32 %t41, 0
  br i1 %pred.27, label %logic.skip.33, label %logic.rhs.32
logic.rhs.32:
  %t42 = load i32, ptr %slot.14, align 4
  %pred.28 = icmp ne i32 %t42, 0
  %t43 = zext i1 %pred.28 to i32
  %pred.29 = icmp ne i32 %t43, 0
  %t44 = zext i1 %pred.29 to i32
  store i32 %t44, ptr %merge.5, align 4
  br label %logic.join.34
logic.skip.33:
  store i32 1, ptr %merge.5, align 4
  br label %logic.join.34
logic.join.34:
  %t45 = load i32, ptr %merge.5, align 4
  %pred.30 = icmp ne i32 %t45, 0
  br i1 %pred.30, label %if.then.35, label %if.end.36
if.then.35:
  ret i32 4
if.end.36:
  ret i32 0
}
