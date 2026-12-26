// S5 fixed pipeline. Avalon word offsets D and M retain the two existing
// translators at 0x8180 and 0x81a0. Single clock, one DMA task per reset.
module s5_bridge(
 input clk,reset,
 output reg [3:0] boot_led_n, input key_n,
 input [2:0] da,ma,input dw,mw,input [3:0] dbe,mbe,
 input [31:0] dd,md,output reg [31:0] dq,mq,
 input [15:0] din,input vin,output rin,input first,last,
 output [7:0] dout,output vout,input rout,output sof,eof);
 // CPU only, active low. Word 7 was unused.
 always @(posedge clk)
  if(reset) boot_led_n <= 4'hf;
  else if(dw && da==7 && dbe[0]) boot_led_n <= ~dd[3:0];
 reg key_meta,key_down;
 always @(posedge clk) begin
  if(reset) begin key_meta<=0;key_down<=0;end
  else begin key_meta<=~key_n;key_down<=key_meta;end
 end
 wire cs_n,sck,mosi,miso,spi_busy;
 wire [7:0] spi_data;
 // Quartus 13 converts ASMI oe=0 to enabled Cyclone IV output buffers.
 cycloneii_asmiblock asmi(.dclkin(sck),.scein(cs_n),.sdoin(mosi),.data0out(miso),.oe(1'b0));
 flash_reader flash(.clk(clk),.reset(reset),.control(dw && da==4 && dbe[0]),
  .next(dw && da==5 && dbe[0]),.sel(dd[1:0]),.miso(miso),.cs_n(cs_n),
  .sck(sck),.mosi(mosi),.busy(spi_busy),.data(spi_data));
 reg [9:0] width,height;
 reg [18:0] ni,no;
 reg busy,done;
 wire fault;
 // Hardware ID at DMA word 11 is S501. No tunable algorithm registers.
 s5_front #(.REQUIRE_CENTER(1)) pipe (
  .clk(clk),.reset(reset),.cfg_width(width),.cfg_height(height),
  .s_data(din),.s_valid(vin),.s_ready(rin),.s_sop(first),.s_eop(last),
  .m_data(dout),.m_valid(vout),.m_ready(rout),.m_sop(sof),.m_eop(eof),
  .m_eol(),.m_x(),.m_y(),.protocol_error(fault));
 always @(posedge clk) begin
  if(reset)begin width<=0;height<=0;ni<=0;no<=0;busy<=0;done<=0;end
  else begin
   if(dw && da==2 && &dbe && !busy)width<=dd[9:0];
   if(mw && ma==2 && &mbe && !busy)height<=md[9:0];
   if(vin && rin)begin
    ni<=first?19'd1:ni+1'b1;
    if(first)begin no<=0;busy<=1;done<=0;end
   end
   if(vout && rout)begin
    no<=no+1'b1;
    if(eof)begin busy<=0;done<=1;end
   end
  end
 end
 always @* begin
  case(da)
   4:dq={22'd0,key_down,spi_busy,spi_data};
   1:dq={26'd0,fault,1'b0,done,2'd0,busy};
   2:dq={22'd0,width};
   3:dq={13'd0,ni};
   default:dq=0;
  endcase
  case(ma)
   1:mq={29'd0,fault,done,busy};
   2:mq={22'd0,height};
   3:mq={13'd0,no};
   default:mq=0;
  endcase
 end
endmodule
