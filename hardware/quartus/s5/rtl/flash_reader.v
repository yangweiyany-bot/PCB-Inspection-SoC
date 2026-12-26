// Mode 0, 50 MHz / 8. Only READ (03h), only fixed start addresses.
// CSR word 4: 0 stop, 1 metadata, 2 Golden, 3 Test. Word 5: clock one byte.
module flash_reader(
 input clk,reset,control,next,input [1:0] sel,input miso,
 output reg cs_n, output reg sck,output mosi,output busy,output [7:0] data);
 reg [31:0] shift;
 reg [5:0] left;
 reg [1:0] divider;
 reg meta,sampled;
 assign busy=|left;
 assign data=shift[7:0];
 assign mosi=shift[31];
 always @(posedge clk) begin
  meta<=miso; sampled<=meta;
  if(reset || (control && sel==0)) begin
   left<=0; divider<=0; cs_n<=1; sck<=0; shift<=0;
  end else if(busy) begin
   divider<=divider+1'b1;
   if(&divider) begin
    sck<=~sck;
    if(sck) begin
     shift<={shift[30:0],sampled};
     left<=left-1'b1;
    end
   end
  end else if(control && cs_n) begin
   cs_n<=0; left<=32;
   case(sel)
    1:shift<=32'h03080000;
    2:shift<=32'h03090000;
    default:shift<=32'h03100000;
   endcase
  end else if(next && !cs_n) begin
   left<=8; shift<=0;
  end
 end
endmodule
