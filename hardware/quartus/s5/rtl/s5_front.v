// S5 prototype, Verilog-2001. Input is raster scan, {Golden,Test}.
// Dimensions sampled on SOP. Legal sizes 7..640, inclusive. Synchronous reset.
// All stream state advances under a common enable; invalid cycles are bubbles.
module s5_rows #(parameter B=16, DEPTH=640)(
 input clk, reset, ce, vi, input [B-1:0] di,
 input [9:0] xi,yi, input last,
 output reg v, output reg [9:0] x,y, output reg eop,
 output [B-1:0] top,mid, output reg [B-1:0] bot
);
 // One synchronous read, one delayed write. No same-address read/write:
 // consecutive valid pixels have different columns, even across line ends.
 // Location x stores {previous-previous row,previous row} before read.
 // Quartus 13.0 cannot infer these enabled reads. Latch the read
 // address on an accepted beat and hold it across backpressure.
 wire [2*B-1:0] q;
 assign {top,mid}=q;
 altsyncram #(
   .operation_mode("DUAL_PORT"),.intended_device_family("Cyclone IV E"),
   .ram_block_type("M9K"),.width_a(2*B),.width_b(2*B),
   .widthad_a(10),.widthad_b(10),.numwords_a(DEPTH),.numwords_b(DEPTH),
   .address_reg_b("CLOCK0"),.outdata_reg_b("UNREGISTERED"),
   .width_byteena_a(1),.clock_enable_input_a("BYPASS"),.clock_enable_input_b("BYPASS"),
   .read_during_write_mode_mixed_ports("OLD_DATA"),
   .power_up_uninitialized("TRUE"),.lpm_type("altsyncram")
 ) lines (
   .clock0(clk),.clock1(),.clocken0(1'b1),.clocken1(1'b1),
   .clocken2(1'b1),.clocken3(1'b1),.aclr0(1'b0),.aclr1(1'b0),
   .address_a(x),.addressstall_a(1'b0),.data_a({mid,bot}),
   .wren_a(v && ce && !reset),.byteena_a(1'b1),.rden_a(1'b1),.q_a(),
   .address_b(xi),.addressstall_b(!vi || !ce || reset),.data_b({(2*B){1'b0}}),
   .wren_b(1'b0),.byteena_b(1'b1),.rden_b(1'b1),.q_b(q),.eccstatus()
 );
 always @(posedge clk)
   if(reset) v<=0;
   else if(ce) begin
     v<=vi;
     if(vi) begin x<=xi; y<=yi; bot<=di; eop<=last; end
   end
endmodule

module s5_front #(parameter REQUIRE_CENTER=0)(
 input clk,reset, input [9:0] cfg_width,cfg_height,
 input [15:0] s_data, input s_valid, output s_ready, input s_sop,s_eop,
 output [7:0] m_data,output m_valid,input m_ready,
 output m_sop,m_eop,m_eol,output [9:0] m_x,m_y,output reg protocol_error
);
 reg [9:0] col,row,wmax,hmax;
 reg active;
 wire [9:0] x=s_sop?10'd0:col, y=s_sop?10'd0:row;
 wire [9:0] xmax=s_sop?cfg_width-1'b1:wmax,ymax=s_sop?cfg_height-1'b1:hmax;
 wire line_end=x==xmax,frame_end=line_end && y==ymax;
 reg out_v,out_bit,out_last,out_line;
 reg [9:0] ox,oy;
 wire ce=!out_v || m_ready;
 assign s_ready=ce && !reset;
 assign m_valid=out_v && !reset;
 assign m_data={8{out_bit}};
 assign m_sop=m_valid && (ox==0 && oy==0);
 assign m_eop=m_valid && out_last;
 assign m_eol=m_valid && out_line;
 assign m_x=ox; assign m_y=oy;
 wire legal=cfg_width>=7 && cfg_width<=640 && cfg_height>=7 && cfg_height<=640;
 wire good=(s_sop==!active) && (!s_sop || legal) && s_eop==frame_end;
 wire accept=s_valid && good && !protocol_error;
 always @(posedge clk) begin
   if(reset) begin col<=0;row<=0;active<=0;protocol_error<=0;wmax<=0;hmax<=0;end
   else if(ce && s_valid && !protocol_error) begin
     if(!good) protocol_error<=1;
     else begin
       if(s_sop) begin wmax<=xmax;hmax<=ymax;end
       active<=!frame_end;
       col<=line_end?0:x+1'b1;
       row<=frame_end?0:line_end?y+1'b1:y;
     end
   end
 end
 // Carry end-of-line and end-of-frame with the bottom-right pixel.
 // A valid output is enabled only after two fresh rows and columns.
 wire gv,gl;wire [9:0] gx,gy;wire[15:0] gt,gm,gb;
 s5_rows #(16,640) gray(clk,reset,ce,accept,s_data,x,y,frame_end,gv,gx,gy,gl,gt,gm,gb);
 reg gline;
 function [7:0] lo3;
  input [7:0] a,b,c;reg[7:0] t;
  begin t=a<b?a:b;lo3=t<c?t:c;end
 endfunction
 function [7:0] hi3;
  input [7:0] a,b,c;reg[7:0] t;
  begin t=a>b?a:b;hi3=t>c?t:c;end
 endfunction
 // Vertical reductions and two column delays, then horizontal reductions.
 reg [31:0] v0,v1,v2;
 reg [15:0] c0,c1,center;
 reg vv,hv,vl,hl,ve,he;
 reg [9:0] vx,vy,hx,hy;
 reg [7:0] lg,hg,lt,ht;
 reg ev,eb,el,ee;
 reg [9:0] ex,ey;
 wire [8:0] gc={1'b0,center[15:8]},tc={1'b0,center[7:0]};
 always @(posedge clk)
  if(reset)begin vv<=0;hv<=0;ev<=0;end
  else if(ce)begin
   if(accept)gline<=line_end;
   vv<=gv;
   if(gv)begin
     v0<={lo3(gt[15:8],gm[15:8],gb[15:8]),hi3(gt[15:8],gm[15:8],gb[15:8]),
          lo3(gt[7:0],gm[7:0],gb[7:0]),hi3(gt[7:0],gm[7:0],gb[7:0])};
     v1<=v0;v2<=v1;c0<=gm;c1<=c0;vx<=gx;vy<=gy;vl<=gline;ve<=gl;
   end
   hv<=vv && vx>=2 && vy>=2;
   if(vv)begin
     lg<=lo3(v0[31:24],v1[31:24],v2[31:24]);
     hg<=hi3(v0[23:16],v1[23:16],v2[23:16]);
     lt<=lo3(v0[15:8],v1[15:8],v2[15:8]);
     ht<=hi3(v0[7:0],v1[7:0],v2[7:0]);
     center<=c1;hx<=vx-2'd2;hy<=vy-2'd2;hl<=vl;he<=ve;
   end
   ev<=hv;
   if(hv)begin
     eb<=(gc>{1'b0,ht}+9'd32)||({1'b0,lt}>gc+9'd32)||
         (tc>{1'b0,hg}+9'd32)||({1'b0,lg}>tc+9'd32);
     ex<=hx;ey<=hy;ee<=he;el<=hl;
   end
  end
 // Separate binary row stores, no cross-stage sharing.
 wire av,ae,atop,amid,abot;wire [9:0] ax,ay;
 s5_rows #(1,638) vote(clk,reset,ce,ev,eb,ex,ey,ee,av,ax,ay,ae,atop,amid,abot);
 reg al,ac,sv,sb,se,sl;
 reg [9:0] sx,sy;
 reg [1:0] q1,q2;
 wire [1:0] q0={1'b0,atop}+{1'b0,amid}+{1'b0,abot};
 wire [3:0] votes={2'b0,q0}+{2'b0,q1}+{2'b0,q2};
 always @(posedge clk)
  if(reset) sv<=0;
  else if(ce)begin
   if(ev)al<=el;
   sv<=av && ax>=2 && ay>=2;
   if(av)begin
     q1<=q0;q2<=q1;ac<=amid;
     sb<=(votes>=4'd5) && (!REQUIRE_CENTER || ac);
     sx<=ax-2'd2;sy<=ay-2'd2;se<=ae;sl<=al;
   end
  end
 wire dv,de,dt,dm,db;wire [9:0] dx,dy;
 s5_rows #(1,636) dilate(clk,reset,ce,sv,sb,sx,sy,se,dv,dx,dy,de,dt,dm,db);
 reg dl,d1,d2;
 wire d0=dt|dm|db;
 always @(posedge clk)
  if(reset)out_v<=0;
  else if(ce)begin
   if(sv)dl<=sl;
   out_v<=dv && dx>=2 && dy>=2;
   if(dv)begin
     d1<=d0;d2<=d1;out_bit<=d0|d1|d2;
     ox<=dx-2'd2;oy<=dy-2'd2;out_last<=de;out_line<=dl;
   end
  end
endmodule
