//HolyC operator precedence differs from C: shifts bind tighter than +, & tighter than ==
"%d\n",1+2<<3;
"%d\n",6&3==2;
"%d\n",1|2^3;
"%d\n",2<3<4;
"%d\n",4<3<4;
"%d\n",5^^0;
"%d\n",0^^0;
