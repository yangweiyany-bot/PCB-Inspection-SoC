module flash_tb;
reg clk=0,rst=1,ctrl=0,step=0,miso=0;
reg [1:0] sel=0;
wire cs,sck,mosi,busy;wire [7:0] data;
flash_reader dut(clk,rst,ctrl,step,sel,miso,cs,sck,mosi,busy,data);
always #10 clk=~clk;
integer n=0,i,k;
reg [31:0] cmd=0;
reg [23:0] fixture=24'h80a5ff;
always @(posedge sck)if(!cs)begin
 if(n<32)cmd={cmd[30:0],mosi};
 n=n+1;
end
always @(negedge sck)if(n>=32 && n<56)miso<=fixture[55-n];
task send;input [1:0] s;input read;
begin
 @(negedge clk);ctrl=!read;step=read;sel=s;
 @(negedge clk);ctrl=0;step=0;
 while(busy)@(negedge clk);
end endtask
initial begin
 repeat(4)@(negedge clk);rst=0;
 for(i=1;i<=3;i=i+1)begin
  n=0;send(i,0);
  if(n!=32||cs||cmd!==(i==1?32'h03080000:i==2?32'h03090000:32'h03100000))$fatal;
  for(k=0;k<3;k=k+1)begin
   repeat(9)@(negedge clk);
   send(0,1);if(cs||sck||data!==fixture[23-k*8 -:8])$fatal;
  end
  send(0,0);if(!cs||n!=56)$fatal;
 end
 @(negedge clk);ctrl=1;sel=3;@(negedge clk);ctrl=0;
 repeat(20)@(negedge clk);rst=1;@(negedge clk);if(!cs||busy||sck)$fatal;
 $display("PASS READ03 080000 090000 100000 MSB stream pause stop reset");$finish;
end
initial #100000 $fatal;
endmodule
