#!/bin/sh
if [ "$1" = "x" ];then
echo  "yes"
else
  echo no
fi
for f in a b c;do echo $f;done
foo(){ echo hi; }
