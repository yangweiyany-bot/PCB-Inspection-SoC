// Fixed production path. Reads of word 0 report S5, reserved words are RAZ/WI.
module stage5_route(
 input wire clk,reset,
 input wire [2:0] avs_address,input wire avs_read,avs_write,
 input wire [31:0] avs_writedata,input wire [3:0] avs_byteenable,
 output wire [31:0] avs_readdata,
 input wire [15:0] sink_data,input wire sink_valid,output wire sink_ready,
 input wire sink_startofpacket,sink_endofpacket,
 output wire [15:0] process_data,output wire process_valid,input wire process_ready,
 output wire process_startofpacket,process_endofpacket);
 assign avs_readdata={31'd0,avs_read && avs_address==0};
 assign sink_ready=!reset && process_ready;
 assign process_valid=!reset && sink_valid;
 assign process_data=sink_data;
 assign process_startofpacket=sink_startofpacket;
 assign process_endofpacket=sink_endofpacket;
endmodule
