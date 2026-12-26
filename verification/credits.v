// Ordered Avalon model. Fixed latency and row spacing are synthetic.
module credits;
parameter LIMIT=4, GROUPS=1;
reg clk=0,reset=1,wr=0,waitbus=0,rv=0,ready=0;
reg [31:0] wd;
reg [3:0] csr;
reg [15:0] data;
wire [31:0] a,q;
wire rd,v,first,last;
wire [15:0] pair;
image_pair_dma #(.INFLIGHT(LIMIT),.GROUPED(GROUPS)) u(
 clk,reset,csr,1'b1,wr,wd,4'hf,q,,,a,rd,,waitbus,data,rv,pair,v,ready,first,last,
 1'b0,1'b0,1'b0,1'b0,4'd0);
always #10 clk=~clk;
integer cy=0,cmd=0,ret=0,ng=0,nt=0,pixels=0,n=0,begin_cy=0,prev_due=0,changes=0;
integer due[0:7],addr[0:7];
integer freeze=0,stopread=0,block=0,slow=0,oldrow=-1,delay,peak=0,fmax=0;
reg [31:0] r=32'hf7412356,ha;
reg [17:0] stalled;
reg hold=0,bp=0;
function [7:0] pat;
 input integer pos;
 input integer test;
 begin pat=(pos*73+(pos>>6)+(test?133:7))&255;end
endfunction
task fail;
 input [320:0] msg;
 begin $display("FAIL %s at %d",msg,cy);$finish; end
endtask
always @(negedge clk) begin
 r={r[30:0],r[31]^r[21]^r[1]^r[0]};
 waitbus=block || (r[5]&&r[7]);
 ready=!freeze && (r[3]||r[2]);
 rv=!reset && !stopread && cmd>ret && due[ret%8]<=cy && (!slow || r[9]);
 if(rv)data={pat((addr[ret%8]&1048575)+1,addr[ret%8]>>20&1),
             pat(addr[ret%8]&1048575,addr[ret%8]>>20&1)};
end
always @(posedge clk) begin
 cy=cy+1;
 if(cy>400000)fail("watchdog");
 if(reset || u.start_ok)begin
  cmd=0;ret=0;ng=0;nt=0;pixels=0;oldrow=-1;prev_due=0;hold=0;bp=0;begin_cy=cy;changes=0;peak=0;fmax=0;
 end else begin
  if(u.outstanding!==cmd-ret || cmd-ret>LIMIT || u.reserved>4 || u.fifo_count>4)fail("credits");
  if(hold && (!rd || a!==ha))fail("stalled address");
  if(bp && (!v || {pair,first,last}!==stalled))fail("stalled output");
  hold=rd&&waitbus;ha=a;bp=v&&!ready;stalled={pair,first,last};
  if(rd&&!waitbus)begin
   if(a[0] || (a&1048575)>=n || (a>>20!=16 && a>>20!=17))fail("range");
   if(a[20])begin if((a&1048575)!=nt*2 || nt>=ng)fail("Test order");nt=nt+1;end
   else begin if((a&1048575)!=ng*2)fail("Golden order");ng=ng+1;end
   if((a>>10)!=oldrow)changes=changes+1;
   delay=prev_due+(((a>>10)==oldrow)?1:8);
   prev_due=(cy+12>delay)?cy+12:delay;oldrow=a>>10;
   addr[cmd%8]=a;due[cmd%8]=prev_due;cmd=cmd+1;
  end
  if(rv)ret=ret+1;
  if(cmd-ret>peak)peak=cmd-ret;
  if(u.fifo_count>fmax)fmax=u.fifo_count;
  if(v&&ready)begin
   if(pair!=={pat(pixels,0),pat(pixels,1)} || first!==(pixels==0) || last!==(pixels==n-1))fail("pair/SOP/EOP");
   pixels=pixels+1;
  end
 end
end
task setreg;
 input integer x,y;
 begin @(negedge clk);#1;csr=x;wr=1;wd=y;@(negedge clk);#1;wr=0;end
endtask
task start;
 input integer w,h,t;
 begin setreg(0,16);repeat(10)@(posedge clk);n=w*h;setreg(4,w);setreg(5,h);setreg(6,t);setreg(0,1);end
endtask
task finishok;
 begin
  wait(u.done);@(negedge clk);
  if(u.error || u.aborted || u.pending || pixels!=n || ng!=((n+1)/2) || ng!=nt || ret!=cmd || u.reserved!=0 || peak!=LIMIT)fail("completion");
  if(n==4096)$display("MODEL limit=%0d grouped=%0d ticks=%0d row_runs=%0d peak=%0d",LIMIT,GROUPS,cy-begin_cy,changes,peak);
 end
endtask
integer h;
initial begin
 repeat(4)@(negedge clk);#1;reset=0;
 start(64,64,1000);finishok;
 slow=1;
 for(h=7;h<16;h=h+1)begin
  freeze=1;start(7,h,1000);repeat(300)@(posedge clk);
  if(u.fifo_count!=4 || u.reserved!=4)fail("full");
  freeze=0;finishok;
 end
 // A held command cannot be retracted by cancellation.
 block=1;start(16,16,200);repeat(4)@(posedge clk);setreg(0,2);
 repeat(6)@(posedge clk);if(!rd || !u.busy)fail("abort hold");
 block=0;wait(u.done);if(!u.aborted || cmd!=ret)fail("abort drain");
 stopread=1;start(9,9,500);wait(u.outstanding==LIMIT);setreg(0,2);
 repeat(8)@(posedge clk);if(!u.busy)fail("early idle");
 stopread=0;wait(u.done);if(!u.aborted || cmd!=ret)fail("pending cancel");
 stopread=1;start(9,9,25);wait(u.timed_out);if(!u.busy || !u.error)fail("timeout");
 stopread=0;wait(u.done);if(ret!=cmd)fail("timeout drain");
 start(8,8,500);finishok;
 start(9,9,500);wait(u.pending);@(negedge clk);#1;reset=1;repeat(4)@(negedge clk);#1;reset=0;
 start(17,19,500);finishok;
 $display("PASS depth=%0d groups=%0d",LIMIT,GROUPS);$finish;
end
endmodule
